#include "Container.h"

#include "pash/core/Codec.h"
#include "pash/core/Error.h"

#include <pash/algo/Kdf.h>
#include <pash/algo/Random.h>
#include <pash/algo/SecureBuffer.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace pash::core::detail
{

namespace
{

constexpr std::array<std::byte, 8> kMagic = { std::byte{ 'P' }, std::byte{ 'A' }, std::byte{ 'S' }, std::byte{ 'H' },
                                              std::byte{ 'V' }, std::byte{ 'L' }, std::byte{ 'T' }, std::byte{ 0 } };

// Field offsets (Container.h).
constexpr std::size_t kVersionAt = 8;
constexpr std::size_t kKdfIdAt = 10;
constexpr std::size_t kAeadIdAt = 11;
constexpr std::size_t kMemoryAt = 12;
constexpr std::size_t kPassesAt = 16;
constexpr std::size_t kLanesAt = 20;
constexpr std::size_t kSaltAt = 24;
constexpr std::size_t kGenerationAt = 40;
constexpr std::size_t kNonceAt = 56;
constexpr std::size_t kLengthAt = 80;
static_assert(kLengthAt + 8 == kHeaderSize);

std::uint64_t ReadLittle(std::span<const std::byte> bytes, std::size_t at, std::size_t size) noexcept
{
    std::uint64_t value = 0;
    for (std::size_t i = size; i > 0; --i)
    {
        value = (value << 8) | static_cast<std::uint8_t>(bytes[at + i - 1]);
    }
    return value;
}

void WriteLittle(std::span<std::byte> bytes, std::size_t at, std::size_t size, std::uint64_t value) noexcept
{
    for (std::size_t i = 0; i < size; ++i)
    {
        bytes[at + i] = static_cast<std::byte>(value & 0xFF);
        value >>= 8;
    }
}

template <std::size_t N>
void ReadArray(std::span<const std::byte> bytes, std::size_t at, std::array<std::byte, N>& out) noexcept
{
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at), N, out.begin());
}

template <std::size_t N>
void WriteArray(std::span<std::byte> bytes, std::size_t at, const std::array<std::byte, N>& in) noexcept
{
    std::copy_n(in.begin(), N, bytes.begin() + static_cast<std::ptrdiff_t>(at));
}

} // namespace

ParsedContainer ParseContainer(std::span<const std::byte> file)
{
    if (file.size() < kMagic.size() || !std::equal(kMagic.begin(), kMagic.end(), file.begin()))
    {
        throw FormatError("not a pash vault");
    }
    if (file.size() < kHeaderSize + algo::kTagSize)
    {
        throw FormatError("the vault file is truncated");
    }

    const auto version = static_cast<std::uint16_t>(ReadLittle(file, kVersionAt, 2));
    if (version != kFormatVersion)
    {
        throw FormatError("unsupported vault version " + std::to_string(version));
    }
    const auto kdfId = static_cast<std::uint8_t>(file[kKdfIdAt]);
    if (kdfId != kKdfArgon2id)
    {
        throw FormatError("unsupported key derivation " + std::to_string(kdfId) + " in the vault header");
    }
    const auto aeadId = static_cast<std::uint8_t>(file[kAeadIdAt]);
    if (aeadId != kAeadXChaCha20Poly1305)
    {
        throw FormatError("unsupported cipher " + std::to_string(aeadId) + " in the vault header");
    }

    ParsedContainer parsed;
    parsed.header.kdf = {
        .memoryKiB = static_cast<std::uint32_t>(ReadLittle(file, kMemoryAt, 4)),
        .passes = static_cast<std::uint32_t>(ReadLittle(file, kPassesAt, 4)),
        .lanes = static_cast<std::uint32_t>(ReadLittle(file, kLanesAt, 4)),
    };
    // Before anything is allocated: a damaged or crafted header must not demand gigabytes or minutes.
    try
    {
        algo::ValidateKdfParams(parsed.header.kdf);
    }
    catch (const std::invalid_argument& e)
    {
        throw FormatError(std::string("the vault header has ") + e.what());
    }

    const std::uint64_t length = ReadLittle(file, kLengthAt, 8);
    if (length > kMaxPayloadSize)
    {
        throw FormatError("the vault payload is too large");
    }
    parsed.payloadSize = static_cast<std::size_t>(length);
    const std::size_t expected = kHeaderSize + parsed.payloadSize + algo::kTagSize;
    if (file.size() != expected)
    {
        throw FormatError("the vault file is truncated or damaged: expected " + std::to_string(expected) +
                          " bytes, found " + std::to_string(file.size()));
    }

    ReadArray(file, kSaltAt, parsed.header.salt);
    ReadArray(file, kGenerationAt, parsed.header.generation);
    ReadArray(file, kNonceAt, parsed.nonce);
    return parsed;
}

VaultHeader NewHeader(const algo::KdfParams& kdf)
{
    VaultHeader header;
    header.kdf = kdf;
    algo::RandomBytes(header.salt);
    algo::RandomBytes(header.generation);
    return header;
}

void NewGeneration(VaultHeader& header)
{
    algo::RandomBytes(header.generation);
}

void ValidateUserKdf(const algo::KdfParams& kdf)
{
    try
    {
        algo::ValidateKdfParams(kdf);
    }
    catch (const std::invalid_argument& e)
    {
        throw InvalidValue(e.what());
    }
}

algo::Key DeriveVaultKey(const algo::SecureString& password, const VaultHeader& header)
{
    try
    {
        return algo::DeriveKey(password, header.salt, header.kdf);
    }
    catch (const std::invalid_argument& e)
    {
        throw FormatError(std::string("cannot derive the vault key: ") + e.what());
    }
}

std::vector<std::byte> SealContainer(const Vault& vault, const VaultHeader& header, const algo::Key& key)
{
    const algo::SecureString plain = EncodeXml(vault);
    if (plain.Size() > kMaxPayloadSize)
    {
        throw InvalidOperation("the vault is too large to save: " + std::to_string(plain.Size() >> 20) +
                               " MiB of XML, at most " + std::to_string(kMaxPayloadSize >> 20) + " MiB");
    }

    std::array<std::byte, algo::kNonceSize> nonce{};
    algo::RandomBytes(nonce);

    std::vector<std::byte> file(kHeaderSize + plain.Size() + algo::kTagSize);
    const std::span<std::byte> bytes(file);
    std::copy(kMagic.begin(), kMagic.end(), bytes.begin());
    WriteLittle(bytes, kVersionAt, 2, kFormatVersion);
    bytes[kKdfIdAt] = std::byte{ kKdfArgon2id };
    bytes[kAeadIdAt] = std::byte{ kAeadXChaCha20Poly1305 };
    WriteLittle(bytes, kMemoryAt, 4, header.kdf.memoryKiB);
    WriteLittle(bytes, kPassesAt, 4, header.kdf.passes);
    WriteLittle(bytes, kLanesAt, 4, header.kdf.lanes);
    WriteArray(bytes, kSaltAt, header.salt);
    WriteArray(bytes, kGenerationAt, header.generation);
    WriteArray(bytes, kNonceAt, nonce);
    WriteLittle(bytes, kLengthAt, 8, plain.Size());

    algo::Seal(bytes.subspan(kHeaderSize, plain.Size()),
               bytes.subspan(kHeaderSize + plain.Size()).first<algo::kTagSize>(), key,
               std::span<const std::byte, algo::kNonceSize>(nonce), bytes.first(kHeaderSize), plain.Bytes());
    return file;
}

Vault OpenContainer(std::span<const std::byte> file, const ParsedContainer& parsed, const algo::Key& key)
{
    algo::SecureBuffer plain(parsed.payloadSize);
    const bool opened = algo::Open(plain.Span(), key, std::span<const std::byte, algo::kNonceSize>(parsed.nonce),
                                   file.first(kHeaderSize), file.subspan(kHeaderSize, parsed.payloadSize),
                                   file.subspan(kHeaderSize + parsed.payloadSize).first<algo::kTagSize>());
    if (!opened)
    {
        throw AuthError("wrong password or corrupted vault");
    }
    try
    {
        return DecodeXml(std::string_view(reinterpret_cast<const char*>(plain.Data()), plain.Size()));
    }
    catch (const FormatError& e)
    {
        throw FormatError(std::string("the vault contents are damaged: ") + e.what());
    }
}

} // namespace pash::core::detail

namespace pash::core
{

VaultHeader ReadVaultHeader(std::span<const std::byte> file)
{
    return detail::ParseContainer(file).header;
}

} // namespace pash::core
