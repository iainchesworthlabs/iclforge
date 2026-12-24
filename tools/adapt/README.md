# Adapting an open branch to the re-laid-out tree

The directories of the repository changed in stages. The tools here help you to bring an older open branch up to date. The scripts that moved the files are only in the history, up to the commit `8d2507bae`.

## The move maps

Each stage moved its files in one commit, without changes to their content. `moves.py <commit>` reads that commit and prints a list of `old<TAB>new`. With `--json`, it prints `{"moves": {...}}`. It fails for a commit that has other changes.

| stage | commit | renames | what moved |
|---|---|---:|---|
| C1 | `bcf6c7f71` | 393 | the four AC-4 libraries into AC-3's layout, one library |
| C2 | `893f3c7bc` | 26 | arithmetic into base, admbridge into adm, signing split |
| C3 | `4fa28ebdd` | 45 | mp4, mpegts, matroska, iamf and iec61937 into containers |
| C4 names | `5a3dc0e81` | 66 | the AC-4 tests' files and helpers to names without a library's prefix |
| C4 | `9e42f3632` | 4 | AC-4's object metadata semantics and object rendering to oba |
| C5 | `971ec6e68` | 35 | AC-4's FFT, MDCT, KBD, QMF banks and tables into dsp/tiered |
| C6 | `895aaad7e` | 2 | the family's version template to base |
| C6 | `f83b18bac` | 6 | WAV reading and writing to base |
| C6 | `798d14636` | 4 | the level and loudness meters to base |
| M3 | `d3d61fb0f` | 2 | the complex type and the Stockham passes to dsp/detail |
| M3 | `2f04a1831` | 3 | base's arithmetic headers out of its installed include/ |
| C7-1 | `43ecd2401` | 1,199 | the libraries to libs/, tests and fuzz beside them, tests/support, external/ |
| C7-2 | `9aa9bfdfb` | 682 | the products to apps/, the notices to notices/ |
| C7-3 | `94c3bd8d6` | 290 | the bindings to bindings/, the firmware to firmware/ |
| C7-4 | `030af657f` | 201 | tests/golden to testdata/ |
| C7-5 | `8a0d74baf` | 1 | tools/checks/layering.json to projects.json |
| C7-7 | `ff2cf9fc7` | 12 | adapt_branch.ps1 and the scripts it runs to tools/adapt/ |

## Adapting a branch

Do these steps in this order:

1. Merge the tree before the stage into the branch. Do not rebase a branch that you pushed.
2. Merge the last commit of the stage: `git -c merge.directoryRenames=true merge <tip>`. Git then moves the changes and the new files of the branch.
3. If there are conflicts, use the new path in each one. These are lines that the branch and the stage changed.
4. If git did not find a moved file, find its new path with `moves.py <commit> | grep <old path>`.

For a branch that is older than the stages S2 and S3, use `adapt_branch.ps1`. It runs the scripts of those stages (`n1b_apply.py`, `n1b_cmake.py`, `n1b_paths.py`, `n1b_names.py`) on the branch, and then merges the tip. For the later stages, use the steps above.

`python3 -m unittest discover -s tools/adapt` runs the tests, also in CI.
