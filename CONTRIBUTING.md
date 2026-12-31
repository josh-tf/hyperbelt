# Contributing

Problems and ideas are welcome as [issues](../../issues). So are pull requests:

- **Translations:** where the mod has a `translations` folder, edit your language's file there and change only the `msgstr` lines. Keep placeholders such as `{0}`. The README says how to add a language. You don't need any tools: GitHub checks the file.
- **Code:** run `scripts/lint.sh` before you push (it needs [uv](https://docs.astral.sh/uv/), Node and shellcheck, but not Unreal). `scripts/lint.sh --fix` fixes what it can.
- **Windows and buildings:** text needs a contrast of at least 4.5:1 with what is behind it. Don't show a state by colour alone, and give buttons with only an icon a tooltip.

Pull request titles start with the kind of change, such as `fix(l10n): update German translation` or `feat: add a Mk.7`. The kinds are feat, fix, docs, chore, refactor, perf, test, build, ci, style and revert.
