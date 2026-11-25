#include "Form.h"

#include "Common.h"

#include <pash/algo/Password.h>
#include <pash/algo/SecureString.h>
#include <pash/algo/Wipe.h>
#include <pash/console/Error.h>
#include <pash/console/ListView.h>
#include <pash/console/Prompts.h>
#include <pash/console/Secret.h>
#include <pash/core/Error.h>
#include <pash/core/Names.h>
#include <pash/sdk/sdk.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace edit
{

namespace
{

using namespace pash;
using console::ListLine;
using console::ListSpan;

struct DraftField
{
    std::string name;
    algo::SecureString value;
    bool sensitive = false;
    bool changed = false; ///< Shown with a '*' until the form is saved.
};

/**
 * @brief A string that is wiped when it goes, for what the plain prompts return.
 */
struct Typed
{
    std::string text;

    ~Typed()
    {
        algo::SecureWipe(text.data(), text.size());
    }
};

class Form
{
public:
    Form(sdk::Context& ctx, const core::VaultPath& path, const core::Entry* entry)
        : _ctx(ctx), _console(ctx.GetConsole()), _path(path), _shownPath(console::EscapeControls(path.ToString())),
          _isNew(!entry), _timeout(ctx.IdleTimeout()), _view(_console)
    {
        if (entry)
        {
            _fields.reserve(entry->FieldCount());
            for (const core::Field& field : entry->Fields())
            {
                _fields.push_back({ field.name, algo::SecureString(field.value), field.sensitive, false });
            }
            _note = algo::SecureString(entry->Note());
        }
        _prompt.timeout = _timeout;
        _prompt.transient = true;
        _secret.timeout = _timeout;
        _secret.transient = true;
    }

    sdk::ExitCode Run()
    {
        _view.Select(0);
        for (;;)
        {
            Refresh();
            const std::optional<console::KeyEvent> key = _view.NextKey(_timeout);
            _status.clear();
            if (!key)
            {
                return TimedOut();
            }
            try
            {
                if (const std::optional<sdk::ExitCode> done = Handle(*key))
                {
                    return *done;
                }
            }
            catch (const console::TimeoutError&)
            {
                return TimedOut();
            }
            catch (const core::Error& e)
            {
                Problem(e.what());
            }
        }
    }

private:
    // ---------- keys

    std::optional<sdk::ExitCode> Handle(const console::KeyEvent& key)
    {
        using console::Key;
        namespace Modifier = console::Modifier;
        const auto plain = [&](char32_t c) {
            return key.key == Key::Char && key.modifiers == Modifier::None && key.codepoint == c;
        };
        const bool moves = key.modifiers == Modifier::Alt || key.modifiers == Modifier::Shift;
        const std::optional<std::size_t> field = SelectedField();

        if (key.key == Key::Closed)
        {
            _view.Close();
            return sdk::ExitCode::Interrupted;
        }
        if (plain('q') || key.Is(Key::Escape) || key.IsCtrl('d'))
        {
            return Finish();
        }
        if (key.IsCtrl('c'))
        {
            return Cancel();
        }
        if (plain('a'))
        {
            Add();
        }
        else if (plain('n') || ((key.Is(Key::Enter) || plain('e')) && !field))
        {
            EditNote();
        }
        else if (!field)
        {
            return std::nullopt; // the keys below are about a field
        }
        else if (key.Is(Key::Enter) || plain('e'))
        {
            EditValue(*field);
        }
        else if ((key.key == Key::Up && moves) || plain('K'))
        {
            Move(*field, true);
        }
        else if ((key.key == Key::Down && moves) || plain('J'))
        {
            Move(*field, false);
        }
        else if (plain('d') || key.Is(Key::Delete))
        {
            Delete(*field);
        }
        else if (plain('r'))
        {
            Rename(*field);
        }
        else if (plain('s'))
        {
            DraftField& f = _fields[*field];
            f.sensitive = !f.sensitive;
            f.changed = true;
        }
        else if (plain('g'))
        {
            Generate(*field);
        }
        else if (plain('v'))
        {
            Reveal(*field);
        }
        return std::nullopt;
    }

    // ---------- what the keys do

    void EditValue(std::size_t index)
    {
        DraftField& field = _fields[index];
        const std::string label = Quote(field.name);
        if (field.sensitive)
        {
            // A new value, hidden: the old one is never put on the screen.
            algo::SecureString value;
            algo::SecureString again;
            console::SecretSinkFor sink(value);
            console::SecretSinkFor scratch(again);
            if (!Ask([&] {
                    console::ReadSecretConfirmed(_console, "New value of " + label + ": ", "Again: ", sink, scratch, 1,
                                                 _secret);
                }))
            {
                return;
            }
            if (value.View().empty())
            {
                _status = "nothing typed: the value stays";
                return;
            }
            core::ValidateFieldValue(value.View());
            field.value = std::move(value);
        }
        else
        {
            Typed typed;
            const std::string_view old = field.value.View();
            if (!Ask([&] {
                    typed.text = old.find('\n') == std::string_view::npos
                                     ? console::ReadLine(_console, label + ": ", old, _prompt)
                                     : console::EditText(_console, label + ": ", old, _prompt);
                }) ||
                typed.text == old)
            {
                return;
            }
            core::ValidateFieldValue(typed.text);
            field.value = algo::SecureString(typed.text);
        }
        field.changed = true;
    }

    void EditNote()
    {
        Typed typed;
        if (!Ask([&] { typed.text = console::EditText(_console, "Note: ", _note.View(), _prompt); }) ||
            typed.text == _note.View())
        {
            return;
        }
        core::ValidateFieldValue(typed.text);
        _note = algo::SecureString(typed.text);
    }

    void Add()
    {
        Typed name;
        if (!Ask([&] { name.text = console::ReadLine(_console, "Name of the new field: ", {}, _prompt); }))
        {
            return;
        }
        if (name.text.empty())
        {
            return;
        }
        core::ValidateFieldName(name.text);
        if (Find(name.text))
        {
            Problem(Quote(name.text) + " is there already");
            return;
        }

        DraftField field{ name.text, {}, core::GuessSensitive(name.text), true };
        const std::string label = Quote(field.name);
        if (field.sensitive)
        {
            algo::SecureString again;
            console::SecretSinkFor sink(field.value);
            console::SecretSinkFor scratch(again);
            if (!Ask([&] {
                    console::ReadSecretConfirmed(_console, "Value of " + label + ": ", "Again: ", sink, scratch, 1,
                                                 _secret);
                }))
            {
                return;
            }
        }
        else
        {
            Typed value;
            if (!Ask([&] { value.text = console::ReadLine(_console, label + ": ", {}, _prompt); }))
            {
                return;
            }
            field.value = algo::SecureString(value.text);
        }
        core::ValidateFieldValue(field.value.View());

        // After the selected field, or at the end.
        const std::optional<std::size_t> selected = SelectedField();
        const std::size_t at = selected ? *selected + 1 : _fields.size();
        _fields.insert(_fields.begin() + static_cast<std::ptrdiff_t>(at), std::move(field));
        _view.Select(at);
    }

    void Rename(std::size_t index)
    {
        DraftField& field = _fields[index];
        Typed name;
        if (!Ask([&] {
                name.text = console::ReadLine(_console, "Rename " + Quote(field.name) + " to: ", field.name, _prompt);
            }) ||
            name.text.empty() || name.text == field.name)
        {
            return;
        }
        core::ValidateFieldName(name.text);
        if (Find(name.text))
        {
            Problem(Quote(name.text) + " is there already");
            return;
        }
        field.name = name.text;
        field.changed = true;
    }

    void Move(std::size_t index, bool up)
    {
        if (up ? index == 0 : index + 1 >= _fields.size())
        {
            return;
        }
        const std::size_t to = up ? index - 1 : index + 1;
        std::swap(_fields[index], _fields[to]);
        _fields[to].changed = true;
        _view.Select(to);
    }

    void Delete(std::size_t index)
    {
        _status = "deleted " + Quote(_fields[index].name);
        _fields.erase(_fields.begin() + static_cast<std::ptrdiff_t>(index));
        _view.Select(index);
    }

    void Generate(std::size_t index)
    {
        DraftField& field = _fields[index];
        const algo::PasswordPolicy policy;
        field.value = algo::GeneratePassword(policy);
        field.sensitive = true;
        field.changed = true;
        _status = "a new password of " + std::to_string(policy.length) + " characters for " + Quote(field.name);
    }

    void Reveal(std::size_t index)
    {
        const DraftField& field = _fields[index];
        if (!field.sensitive)
        {
            _status = Quote(field.name) + " is not sensitive: it is shown already";
            return;
        }
        (void)Ask([&] { console::Reveal(_console, Quote(field.name) + " of " + _shownPath, field.value.View()); });
    }

    // ---------- leaving

    std::optional<sdk::ExitCode> Finish()
    {
        if (!Dirty())
        {
            _view.Close("nothing changed in " + _shownPath);
            return sdk::ExitCode::Ok;
        }
        static const std::array<std::string, 3> kChoices = { "Save", "Discard the changes", "Keep editing" };
        std::size_t choice = 2;
        if (!Ask([&] {
                choice = console::Choose(_console, "Save the changes to " + _shownPath + "?", kChoices, 0, _prompt);
            }))
        {
            return std::nullopt;
        }
        switch (choice)
        {
        case 0:
            return Save();
        case 1:
            _view.Close("nothing saved to " + _shownPath);
            return sdk::ExitCode::Ok;
        default:
            return std::nullopt;
        }
    }

    std::optional<sdk::ExitCode> Cancel()
    {
        if (Dirty())
        {
            bool discard = false;
            if (!Ask([&] {
                    discard = console::Confirm(_console, "Discard the changes to " + _shownPath + "?", false, _prompt);
                }) ||
                !discard)
            {
                return std::nullopt;
            }
            _view.Close("nothing saved to " + _shownPath);
        }
        else
        {
            _view.Close();
        }
        return sdk::ExitCode::Interrupted;
    }

    sdk::ExitCode Save()
    {
        core::Vault& vault = _ctx.EditVault();
        if (_isNew)
        {
            vault.CreateEntry(_path, false);
        }
        std::vector<core::Field> fields;
        fields.reserve(_fields.size());
        for (const DraftField& field : _fields)
        {
            fields.push_back({ field.name, std::string(field.value.View()), field.sensitive });
        }
        vault.ReplaceFields(_path, std::move(fields));
        vault.SetNote(_path, std::string(_note.View()));
        _view.Close("saved " + _shownPath);
        return sdk::ExitCode::Ok;
    }

    sdk::ExitCode TimedOut()
    {
        _view.Close();
        _ctx.GetSession().RequestLock();
        const auto minutes =
            std::chrono::duration_cast<std::chrono::minutes>(_timeout.value_or(std::chrono::minutes(0)));
        throw sdk::Error(sdk::ExitCode::Error, "nothing was typed for " + std::to_string(minutes.count()) +
                                                   (minutes.count() == 1 ? " minute" : " minutes") +
                                                   ", so nothing was saved");
    }

    // ---------- helpers

    /**
     * @brief Ask a question where the form was. Ctrl-C cancels just the question; a refused answer (two entries
     * that differ) shows on the status line. A timeout goes on to Run().
     * @return Whether it was answered.
     */
    template <class Prompt>
    bool Ask(Prompt&& prompt)
    {
        _view.Suspend();
        try
        {
            prompt();
            return true;
        }
        catch (const console::InterruptedError&)
        {
            return false;
        }
        catch (const console::TimeoutError&)
        {
            throw;
        }
        catch (const console::Error& e)
        {
            Problem(e.what());
            return false;
        }
    }

    void Problem(std::string message)
    {
        _status = std::move(message);
        _statusIsProblem = true;
    }

    std::optional<std::size_t> SelectedField() const noexcept
    {
        const std::size_t row = _view.Selected();
        return row < _fields.size() ? std::optional<std::size_t>(row) : std::nullopt;
    }

    bool Find(std::string_view name) const noexcept
    {
        return std::any_of(_fields.begin(), _fields.end(), [&](const DraftField& f) { return f.name == name; });
    }

    /// Whether the draft differs from the vault.
    bool Dirty() const
    {
        const core::Node* node = _ctx.GetVault().Find(_path);
        const core::Entry* entry = node ? node->AsEntry() : nullptr;
        const std::span<const core::Field> saved = entry ? entry->Fields() : std::span<const core::Field>();
        if (saved.size() != _fields.size())
        {
            return true;
        }
        for (std::size_t i = 0; i < saved.size(); ++i)
        {
            if (saved[i].name != _fields[i].name || saved[i].value != _fields[i].value.View() ||
                saved[i].sensitive != _fields[i].sensitive)
            {
                return true;
            }
        }
        return (entry ? std::string_view(entry->Note()) : std::string_view()) != _note.View();
    }

    // ---------- drawing

    void Refresh()
    {
        using console::styles::Entry;
        using console::styles::Field;
        using console::styles::Muted;
        using console::styles::Sensitive;

        ListLine title{ { { "edit ", {} }, { _shownPath, Entry } }, false };
        if (_isNew)
        {
            title.spans.push_back({ " (new entry)", Muted });
        }
        if (Dirty())
        {
            title.spans.push_back({ " (not saved)", Muted });
        }
        _view.SetHeader({ std::move(title) });

        // The fields as `cat` shows them: position, name, value. A changed one has a '*' after its position.
        std::vector<ListLine> rows;
        const std::size_t indexWidth = std::to_string(_fields.empty() ? 0 : _fields.size() - 1).size();
        std::size_t nameWidth = 0;
        std::vector<std::string> names;
        for (const DraftField& field : _fields)
        {
            names.push_back(console::EscapeControls(field.name));
            nameWidth = std::max(nameWidth, console::DisplayWidth(names.back()));
        }
        // Lines after the first of a value start under it; the view already indents them past its marker.
        const std::string under(indexWidth + 2 + nameWidth + 2, ' ');
        for (std::size_t i = 0; i < _fields.size(); ++i)
        {
            const DraftField& field = _fields[i];
            std::string index = std::to_string(i);
            index = std::string(indexWidth - index.size(), ' ') + index + (field.changed ? "* " : "  ");
            ListLine row{ { { index, Muted },
                            { names[i] + std::string(nameWidth - console::DisplayWidth(names[i]) + 2, ' '), Field } },
                          true };
            if (field.sensitive)
            {
                row.spans.push_back({ std::string(console::Mask(field.value.View())), Sensitive });
            }
            else
            {
                std::string value = console::EscapeControls(field.value.View(), true);
                for (std::size_t at = 0; (at = value.find('\n', at)) != std::string::npos; at += 1 + under.size())
                {
                    value.insert(at + 1, under);
                }
                row.spans.push_back({ std::move(value), {} });
            }
            rows.push_back(std::move(row));
        }
        if (_fields.empty())
        {
            rows.push_back({ { { "(no fields: a adds one)", Muted } }, false });
        }
        // The note: a text area below the fields, after a blank line, as `cat` shows it.
        rows.push_back({ {}, false });
        if (_note.View().empty())
        {
            rows.push_back({ { { "(no note: n writes one)", Muted } }, true });
        }
        else
        {
            rows.push_back({ { { console::EscapeControls(_note.View(), true), {} } }, true });
        }
        _view.SetRows(std::move(rows));

        std::vector<ListLine> footer;
        if (!_status.empty())
        {
            footer.push_back(
                { { { _status, _statusIsProblem ? console::styles::Error : console::styles::Hint } }, false });
        }
        _statusIsProblem = false;
        // The keys by their letters; the arrows, Enter and Esc do the obvious and need no saying.
        footer.push_back({ { { "j/k select  J/K move  e edit  a add  d delete  r rename", Muted } }, false });
        footer.push_back({ { { "s sensitive  g generate  v show  n note  q done  Ctrl-C discard", Muted } }, false });
        _view.SetFooter(std::move(footer));
    }

    sdk::Context& _ctx;
    console::Console& _console;
    core::VaultPath _path;
    std::string _shownPath;
    bool _isNew;
    std::optional<std::chrono::milliseconds> _timeout;
    console::PromptOptions _prompt;
    console::SecretOptions _secret;
    std::vector<DraftField> _fields;
    algo::SecureString _note;
    std::string _status;
    bool _statusIsProblem = false;
    console::ListView _view;
};

} // namespace

pash::sdk::ExitCode RunForm(pash::sdk::Context& ctx, const pash::core::VaultPath& path, const pash::core::Entry* entry)
{
    pash::console::Terminal* terminal = ctx.GetConsole().GetTerminal();
    if (!terminal)
    {
        throw pash::console::NoTerminalError();
    }
    if (!terminal->SupportsVt())
    {
        throw pash::sdk::Error(pash::sdk::ExitCode::Error,
                               "this terminal cannot show the form: it has no escape sequences",
                               "change one field at a time: edit ENTRY FIELD VALUE");
    }
    Form form(ctx, path, entry);
    return form.Run();
}

} // namespace edit
