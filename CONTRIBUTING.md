# Contributing to PocketRF / 参与贡献

Thanks for helping! Issues and pull requests are welcome in English or
Chinese. 欢迎用中文或英文提交 Issue 和 Pull Request。

## Reporting bugs / 报告问题

Please include:

- PocketRF version (Settings > About, or `dpkg -s pocketrf`) and the C0
  system image;
- which Cap is attached;
- the steps, what you expected and what happened;
- the log if you can: run PocketRF from a terminal with
  `POCKETRF_LOG_LEVEL=debug`.

Do not attach dumps of cards, keys or remotes that belong to someone else
or that open real doors, cars or accounts. Use a made-up test card or remove the UID and data.
请不要附上会打开真实门禁、车辆或账户的卡片 / 遥控器数据。

Security problems that could hurt users: please report them privately to
the author (see https://doskey.net) instead of a public issue.

## Pull requests / 提交代码

- Keep `upstream/` unmodified. Changes to the Flipper firmware go into a
  patch in `patches/` (applied by `scripts/apply_patches.sh`), kept as small
  as possible so the next upstream update is easy.
- C0 hardware code lives in `targets/cp0/`, display and input in
  `platform/`.
- Build and run the tests before sending: `cmake -B build -G Ninja &&
  cmake --build build && ctest --test-dir build`. If you change packaging,
  also build the deb (`ARCH=arm64 packaging/build_deb.sh`).
- If you changed what the device does, say how you tested it on a C0 (and
  against a Flipper Zero, where that applies).
- New UI text: run `scripts/i18n_extract.py` (see README, "Language") and,
  if you can, add translations to `i18n/<lang>.po` (Chinese first:
  `i18n/zh_Hans.po` is the reference catalog).
- Use clear commit messages that say what changes and why.
- Do not use the Flipper name or logo for branding.

By submitting a contribution you agree that it is licensed under the
GPLv3, like the rest of the project.
提交的代码按 GPLv3 授权，与项目其他部分相同。
