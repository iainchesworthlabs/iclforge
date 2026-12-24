# Branch protection for `main`

*Maintainer notes about the administration of the repository. The documentation site does not show this page.*

The project uses trunk-based development (GitHub Flow). `main` is the only permanent branch. Each topic branch (`feature/*`, `bugfix/*`, `hotfix/*`, `docs/*`, `chore/*`, and `dependabot/**`) merges directly into it. Releases are tags on `main` (see `docs/releasing.md`). `CONTRIBUTING.md` gives the rules for the names.

A workflow file cannot contain these settings. An administrator sets them in **Settings → Branches** or in **Settings → Rules → Rulesets**. These are the recommended settings for `main`:

| Setting | Value |
|---|---|
| <!-- ste-off -->**Require a pull request before merging**<!-- ste-on --> | On, with **0** approvals. New commits dismiss old approvals. |
| <!-- ste-off -->**Require status checks to pass before merging**<!-- ste-on --> | `Branch Name`, `CI Status` and `Scan dependency diff` |
| <!-- ste-off -->**Require branches to be up to date before merging**<!-- ste-on --> | Off. The merge queue does this. |
| <!-- ste-off -->**Require conversation resolution before merging**<!-- ste-on --> | On |
| <!-- ste-off -->**Do not allow bypassing the above settings**<!-- ste-on --> | On |
| **Restrict who can push to matching branches** | On. Merges are only through pull requests. |
| **Block force pushes** | On |
| **Restrict deletions** | On |

The number of approvals is 0 because the repository has one maintainer. GitHub does not count the approval of the author. With 1 approval, a pull request can merge only with `gh pr merge --admin`.

The mandatory checks have these functions:

| Check | Workflow | Function |
|---|---|---|
| `Branch Name` | `pr-gate.yml` | It examines the name of the branch. |
| `CI Status` | `pr-gate.yml` | It collects the results of the jobs in the gate. It fails if a planned job did not run. |
| `Scan dependency diff` | `dependency-review.yml` | It fails if the pull request adds a dependency with a known vulnerability of moderate severity or higher. |

On 2026-09-30, two of these settings were different on `main`. The rule does not need conversation resolution, and it does not apply to administrators (`enforce_admins` is off). The `merge-queue-main` ruleset also lets administrators bypass it. The administrator decides if these settings change.

### Which jobs feed `CI Status`

`CI Status` needs only the jobs of the gate:

- `Plan`, `Branch Name`, `Static checks`, `Toolchain versions` and `Linux GCC`.
- `Windows MSVC` and `Compare`, when the plan or the queue asks for them.

`Static checks` (`_static.yml`) is one job. It contains the lint, the unit tests of the scripts, the documentation paths and the support matrices. It also contains the checks of the packaging, the fixtures, the quarantine directory and the patch attribution.

`ci.yml` runs after the merge, and its result is `Verify Status`. It cannot block a merge, and neither can `wheels.yml`, `npm.yml` and `esp-component.yml`. If one of them fails, `main-health.yml` opens a `main-red` issue with the merges since the `verified` branch. See [CI for many agents](../docs/ci-agentic.md).

These two rules are important:

- **Do not change the `name:` of `CI Status`.** The rule selects the check by this name. With a different name, all pull requests wait until an administrator edits the rule.
- **Do not make `Performance and memory vs base` a mandatory check.** This job of `_compare.yml` measures the speed and the heap of the encoder on a shared runner, and its result has noise.

`Performance gate` and `Memory gate` give the results of the comparison to `CI Status`. They fail if a workload takes two times as long, or if its heap traffic is two times as large. The labels `perf-regression-approved` and `memory-regression-approved` accept such a change. The comparison runs only in the queue, for a change to the code of a library.

To add a mandatory check, use its exact name. Only an administrator can edit a ruleset.

## Merge queue

The ruleset `merge-queue-main` puts each pull request in a queue after its checks pass. GitHub merges each entry with the latest `main` and runs the mandatory checks again. If they pass, it merges the entry. Thus you do not have to rebase a branch after each merge.

| Parameter | Value |
|---|---|
| `merge_method` | `MERGE` |
| `grouping_strategy` | `ALLGREEN` |
| `max_entries_to_build` | 8 |
| `max_entries_to_merge` | 5 |
| `min_entries_to_merge` | 1 |
| `min_entries_to_merge_wait_minutes` | 5 |
| `check_response_timeout_minutes` | 180 |

The gate takes about a quarter of an hour. Thus an administrator can decrease `min_entries_to_merge_wait_minutes` to 1 and `check_response_timeout_minutes` to 60. If the number of runners changes, examine `max_entries_to_build` again. The GitHub Free plan has a maximum of 20 hosted jobs at the same time.

**The queue does not increase the CI capacity.** The gate of each pull request also runs before the queue, on the same runners. Keep the number of active branches near the number that the runners can process (see `docs/ci-self-hosted-runners.md`).

**A workflow with a mandatory check must also have the `merge_group` trigger.** GitHub runs only such workflows for the queue. Without the trigger, each entry waits until the timeout. `pr-gate.yml` and `dependency-review.yml` have it. Do not add the trigger to a different workflow, because it would then run for each entry without a purpose.

## Code-scanning gate (ruleset, disabled)

The ruleset `code-scanning-gate-main` blocks a merge that has new alerts from PREfast or CodeQL. **It is disabled, and it must stay disabled.**

A `code_scanning` rule waits for an analysis in each category that `main` has: `cpp`, `python`, `javascript-typescript`, `java-kotlin` and PREfast. Only the nightly runs on `main` make these analyses. Thus the rule would block all pull requests. To use such a gate, the project must first analyse each pull request in all the categories.

## Nightly analysis and other visible-only scanners

These workflows run each night on `main`, and not on a pull request:

| Workflow | Tool | Where the results are |
|---|---|---|
| `codeql.yml` | CodeQL | **Security → Code scanning** |
| `msvc-analysis.yml` | MSVC Code Analysis (`/analyze`) | **Security → Code scanning** |
| `static-analysis.yml` | clang-tidy | **Security → Code scanning** |
| `sonarcloud.yml` | SonarCloud | The dashboard of SonarCloud. The job fails if the quality gate for new code fails. |

The cron times are from 02:17 to 02:35 UTC, but GitHub starts the workflows some hours later. See "Nightly analysis window" in `docs/ci-self-hosted-runners.md` and "The tiers" in [CI for many agents](../docs/ci-agentic.md).

If a workflow finds something new, it fails and opens or updates a `nightly-analysis` issue, one for each tool. Close the issue after you correct the findings, or after you dismiss them with a reason.

`osv-scanner.yml`, `zizmor.yml` and `scorecard.yml` also send their results to **Security → Code scanning**. They do not fail a pull request. The branch-protection part of `scorecard.yml` is better with the secret `SCORECARD_READ_TOKEN`. This is a fine-grained token with "Administration: read".

`strip-footers.yml` removes the attribution of tools from pull requests, issues, comments and reviews. It is not a mandatory check. It uses the shared workflow in `icl-common-infra`, so add a new type of footer there.

## Dependabot pull requests

`dependabot-auto-merge.yml` turns on auto-merge for a Dependabot pull request that is not a major update. After the mandatory checks pass, GitHub puts it in the queue. <!-- ste-off -->**Settings → General → Pull Requests → Allow auto-merge**<!-- ste-on --> must be on.

The workflow needs a token of a person, in the secret `MERGE_QUEUE_TOKEN`. The `GITHUB_TOKEN` of Actions has no effect here, because a queue entry from it starts no `merge_group` run. To make the token:

1. Create a fine-grained personal access token for this repository only.
2. Give it read and write access to **Contents** and **Pull requests**.
3. Set an expiry date that you will remember.
4. Keep it in **Settings → Secrets and variables → Dependabot** as `MERGE_QUEUE_TOKEN`. Do not use the store for Actions.

Without the token, or after its expiry date, the **Enable auto-merge** check fails. Make a new token, and then run the failed jobs again.

If a Dependabot pull request has a conflict, Dependabot rebases it (`rebase-strategy` in `.github/dependabot.yml`).
