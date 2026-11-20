# PassBash Development Guide

## Directory Structure

The installation directory of PassBash is structured as follows:

```
pash-install-directory/
  |-- pash(.exe)    # main executable
  |-- plugins/      # plugins directory
  |     |-- ls.dll/so/dylib     # example plugin
  |     |-- cat.dll/so/dylib
  |     |-- git.dll/so/dylib
  |     \-- ...
  \-- vault/        # user's profile directory
        |-- username1/
        |     |-- (.git/)   # if git sync is enabled
        |     \-- pash.db   # encrypted password database
        \-- username2/
```
