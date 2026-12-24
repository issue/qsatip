# Contributing to QSatIP

Bug reports, ideas and pull requests are welcome.

## Bug reports

Please include:

- the platform and the app version (Settings, About);
- the server: its name and model, and whether it is satellite, cable or terrestrial;
- what you did, what you expected and what happened instead;
- a log, if you can. On the desktop, turn on the detailed log in Settings, Logging. On iOS, open
  Settings, Log, and share it. Check it for anything private before you post it.

## Pull requests

- Building and running the tests is described in the [README](README.md#build). Run the tests
  (`ctest --test-dir build`) before you open a pull request.
- C++17 and Qt 6. Follow the style of the code around your change.
- Every source file starts with an SPDX line:
  `SPDX-License-Identifier: GPL-3.0-or-later`.
- Commit messages: a subject that starts with `Add:`, `Fix:` or `Change:`, then a blank line and a
  short plain description of what changed and why.
- Comments only where the code is not obvious.

## Contributor License Agreement

Before your first pull request can be merged, please sign the
[Contributor License Agreement](CLA.md). A bot asks you to do so in the pull request: you sign
with your GitHub account, once for all your contributions.

Why it is needed: QSatIP is GPL-3.0-or-later, but the terms of app stores such as Apple's App
Store do not fit with the GPL. With the agreement, the maintainer may publish your contribution
in the iOS app too. You keep the copyright, and every published version stays available as
source code under GPL-3.0-or-later.
