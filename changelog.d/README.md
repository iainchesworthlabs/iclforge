# Changelog fragments

A pull request does not edit `CHANGELOG.md`. Add one file here for each change that a user can see. The name is `<slug>.<type>.md`, where `<type>` is `added`, `changed`, `deprecated`, `removed`, `fixed` or `security`. The text starts with a **bold sentence** that tells what changed. The details come after it.

```markdown
**`forge qc` reads a TrueHD stream.** It was refused by name. The integrity gate counts ...
```

- **Slug.** Say what changed, in lowercase words with hyphens (`truehd-qc.added.md`). Two pull requests with the same slug have a conflict, so be specific. Do not use a slug again in the same release.
- **No type word at the start.** The release puts the entry below `### Added`, `### Fixed` and so on. Do not start with "Added:".
- **More than one change.** Add one file for each.
- **A change that users do not see** (tests, tools, documentation, CI) needs no file.
- **Never edit `CHANGELOG.md`.** Two pull requests that add text at the same position have a conflict, so `PR Gate` refuses them. Only the pull request of a release edits it.

`python3 tools/release/changelog_tool.py pending` shows the entries as the release will write them. `python3 tools/release/changelog_tool.py assemble --version X --date YYYY-MM-DD` is a step of the release ([Releasing](../docs/releasing.md)). It writes the section and deletes the fragments.

## A branch that already edited `CHANGELOG.md`

```bash
git merge github/main        # CHANGELOG.md may conflict: take either side, extract reads the branch's own diff
python3 tools/release/changelog_tool.py extract --base github/main            # show what it would write
python3 tools/release/changelog_tool.py extract --base github/main --restore  # write, and restore CHANGELOG.md
git add changelog.d CHANGELOG.md && git commit
```

`extract` finds the text that your branch added to `CHANGELOG.md`, and makes a fragment from each entry. The type word at the start of the entry gives the type, and the tool removes it. If there is no type word, use `--default-type added`, or a different type. `--restore` removes your changes from `CHANGELOG.md`.
