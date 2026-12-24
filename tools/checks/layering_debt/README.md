# Known layering debts

[`check_layering.py`](../check_layering.py) fails an `#include` that crosses into another project in one of these conditions:

- The row of the project in [`projects.json`](../projects.json) does not list the other project.
- The other project does not publish the header. A project publishes its `include/` directory and the directories that its row `exposes`.

This directory lists the exceptions that a future change will remove. There is one `.txt` file for each such change, so that two changes do not edit the same lines.

A line has the format `<path of the including file> <the spelling it includes>`. The tool ignores empty lines and lines that start with `#`. If a listed include is not in the tree, the check fails. Thus the change that removes the include must also delete its line, and delete the file after its last line. If there is no `.txt` file, there are no debts.

`check_layering.py --debt-lines` prints all such includes in this format. For a permanent exception, use an `exceptions` entry of `projects.json`, with its reason.
