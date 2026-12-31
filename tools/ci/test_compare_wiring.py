"""Unit tests for how the merge queue's comparisons are wired through the workflows.

stdlib only, like the other suites in tools/ci: these read the workflow files as text. They
pin the seams a change to one file could break without any other file noticing: the gate
calls _compare.yml for a queue entry that changes src/, `CI Status` reads its result, the
gate jobs read labels through compare_gate.py, and the comparisons are no longer in
_ci-core.yml, whose outputs ci.yml's aggregator would otherwise still read.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


def text(name: str) -> str:
    return (WORKFLOWS / name).read_text(encoding="utf-8")


def job(workflow: str, name: str) -> str:
    """The source of one top-level job: from `  name:` to the next job or the end."""
    match = re.search(
        rf"^  {re.escape(name)}:\n(.*?)(?=^  [A-Za-z0-9_-]+:\n|\Z)", text(workflow), re.S | re.M
    )
    if not match:
        raise AssertionError(f"no job {name!r} in {workflow}")
    return match.group(1)


class TheGateCallsTheComparisons(unittest.TestCase):
    def test_the_compare_job_calls_the_reusable_workflow_only_when_the_plan_asks(self):
        compare = job("pr-gate.yml", "compare")
        self.assertIn("uses: ./.github/workflows/_compare.yml", compare)
        self.assertIn("needs.plan.outputs.compare == 'true'", compare)
        # It reads pull request labels, and nothing more than that.
        self.assertRegex(compare, r"permissions:\n\s+contents: read\n\s+pull-requests: read")

    def test_it_is_handed_the_base_the_pull_request_and_a_runner(self):
        compare = job("pr-gate.yml", "compare")
        self.assertIn("base_sha: ${{ needs.plan.outputs.compare_base }}", compare)
        self.assertIn("pr_number: ${{ needs.plan.outputs.compare_pr }}", compare)
        self.assertIn("vars.GATE_COMPARE_RUNNER_JSON || vars.GATE_RUNNER_JSON", compare)

    def test_the_plan_names_the_pull_request_from_the_merge_groups_ref(self):
        gate = text("pr-gate.yml")
        self.assertIn("MG_REF: ${{ github.ref_name }}", gate)
        self.assertIn(r"^gh-readonly-queue/[^/]+/pr-([0-9]+)-", gate)
        for output in ("compare", "compare_base", "compare_pr"):
            self.assertIn(f"{output}: ${{{{ steps.plan.outputs.{output} }}}}", gate)

    def test_only_a_queue_entry_or_a_request_runs_them(self):
        plan = job("pr-gate.yml", "plan")
        # A queue entry: what the planner said about src/, and the merge group's base.
        entry = "if [ \"$(sed -n 's/^compare=//p' plan.out)\" = true ]; then compare=true; fi"
        self.assertIn(entry, plan)
        self.assertLess(plan.index(entry), plan.index('compare_base="$MG_BASE"'))
        # Anything else: only when asked for.
        self.assertIn('if [ "$WANT_COMPARE" = true ]; then compare=true; fi', plan)
        # And never for a change that does not build.
        self.assertIn('if [ "$build" != true ]; then compare=false; fi', plan)

    def test_ci_status_reads_the_result_and_requires_it_when_planned(self):
        status = job("pr-gate.yml", "ci-status")
        self.assertRegex(status, r"needs: \[[^\]]*\bcompare\b[^\]]*\]")
        self.assertIn("R_COMPARE: ${{ needs.compare.result }}", status)
        self.assertIn("WANT_COMPARE: ${{ needs.plan.outputs.compare }}", status)
        self.assertIn('check compare "$R_COMPARE"', status)


class TheGateRunsTheAbiGate(unittest.TestCase):
    """pr-gate.yml calls _abi.yml for a queue entry that can change what the libraries export,
    and `CI Status` reads its result, so an incompatible change cannot reach main."""

    def test_the_abi_job_calls_the_reusable_workflow_only_when_the_plan_asks(self):
        abi = job("pr-gate.yml", "abi")
        self.assertIn("uses: ./.github/workflows/_abi.yml", abi)
        self.assertIn("needs.plan.outputs.abi == 'true'", abi)

    def test_the_plan_takes_the_planners_answer_for_a_queue_entry(self):
        plan = job("pr-gate.yml", "plan")
        self.assertIn("abi: ${{ steps.plan.outputs.abi }}", plan)
        answer = "abi=\"$(sed -n 's/^abi=//p' plan.out)\""
        self.assertIn(f'if [ "$EVENT_NAME" = merge_group ]; then {answer}; fi', plan)

    def test_the_versions_it_needs_are_read_for_a_change_that_builds_nothing_else(self):
        """A change to a symbol list alone builds nothing, and still runs the ABI gate."""
        versions = job("pr-gate.yml", "toolchain-versions")
        self.assertIn("|| needs.plan.outputs.abi == 'true'", versions)

    def test_ci_status_reads_the_result_and_requires_it_when_planned(self):
        status = job("pr-gate.yml", "ci-status")
        self.assertRegex(status, r"needs: \[[^\]]*\babi\b[^\]]*\]")
        self.assertIn("R_ABI: ${{ needs.abi.result }}", status)
        self.assertIn("WANT_ABI: ${{ needs.plan.outputs.abi }}", status)
        self.assertIn('check abi "$R_ABI"', status)

    def test_the_nightly_run_uses_the_same_workflow(self):
        self.assertIn("uses: ./.github/workflows/_abi.yml", job("_ci-core.yml", "abi-gate"))

    def test_only_a_promised_release_can_fail_the_comparison(self):
        self.assertIn(
            'if [ "$ABI_ENFORCE" = "true" ] && [ "$PROMISED" = "true" ]; then',
            job("_abi.yml", "abi"),
        )


class TheGateConfiguresTheEsp32Profiles(unittest.TestCase):
    """pr-gate.yml calls _profiles.yml when the plan marks `esp`, and `CI Status` reads it."""

    def test_the_profiles_job_calls_the_reusable_workflow_only_when_the_plan_asks(self):
        profiles = job("pr-gate.yml", "profiles")
        self.assertIn("uses: ./.github/workflows/_profiles.yml", profiles)
        self.assertIn("needs.plan.outputs.esp == 'true'", profiles)
        self.assertIn("vars.GATE_RUNNER_JSON", profiles)

    def test_the_plan_exports_it(self):
        gate = text("pr-gate.yml")
        self.assertIn("esp: ${{ steps.plan.outputs.esp }}", gate)

    def test_ci_status_reads_the_result_and_requires_it_when_planned(self):
        status = job("pr-gate.yml", "ci-status")
        self.assertRegex(status, r"needs: \[[^\]]*\bprofiles\b[^\]]*\]")
        self.assertIn("R_PROFILES: ${{ needs.profiles.result }}", status)
        self.assertIn("WANT_ESP: ${{ needs.plan.outputs.esp }}", status)
        self.assertIn('check profiles "$R_PROFILES"', status)

    def test_the_reusable_workflow_is_a_workflow_call_in_the_idf_image_that_checks_every_profile(
        self,
    ):
        body = text("_profiles.yml")
        self.assertRegex(body, r"(?m)^on:\n  workflow_call:")
        self.assertIn("container: espressif/idf:v6.1.1", body)
        # every profile of the file, not a list typed here, and the same guard the builds run
        self.assertIn('done < <(python3 "$profile" list)', body)
        self.assertIn('python3 "$profile" verify "$id"', body)
        start = body.index("idf.py -B")
        command = body[start : body.index("reconfigure", start)]
        self.assertIn("-DSDKCONFIG_DEFAULTS=", command)
        self.assertNotIn(" build", command)  # a configure, not a build


class TheReusableWorkflow(unittest.TestCase):
    def test_it_is_a_workflow_call_with_the_measuring_job_and_the_two_gates(self):
        compare = text("_compare.yml")
        self.assertRegex(compare, r"(?m)^on:\n  workflow_call:")
        for name in ("compare", "performance-gate", "memory-gate"):
            with self.subTest(job=name):
                self.assertIsNotNone(job("_compare.yml", name))
        # One job measures both; the two jobs it replaced do not come back.
        for name in ("performance-compare", "memory-compare"):
            with self.subTest(gone=name):
                self.assertNotIn(f"\n  {name}:", compare)

    def test_the_measuring_job_does_not_block_and_does_not_wait_for_a_pull_request_event(self):
        body = job("_compare.yml", "compare")
        self.assertIn("continue-on-error: true", body)
        self.assertIn("timeout-minutes:", body)
        self.assertNotIn("github.event_name", body)
        self.assertNotIn("github.event.pull_request", body)
        self.assertIn("inputs.base_sha", body)

    def test_the_two_verdicts_are_independent_steps_with_their_own_output(self):
        # They were two jobs so that a flake timing the speed benchmarks could not take the
        # memory verdict with it. Sharing one job keeps that only if each measurement is its
        # own step that may fail alone and exports its own output.
        body = job("_compare.yml", "compare")
        for step_id, output in (("perf", "performance_hard"), ("mem", "memory_hard")):
            with self.subTest(step=step_id):
                self.assertIn(f"{output}: ${{{{ steps.{step_id}.outputs.hard_regression }}}}", body)
                step = re.search(rf"id: {step_id}\n(.*?)(?=\n      - |\Z)", body, re.S)
                self.assertIsNotNone(step)
                self.assertIn("continue-on-error: true", step.group(1))
        for step_id in ("base_perf", "run_perf", "run_mem"):
            with self.subTest(step=step_id):
                step = re.search(rf"id: {step_id}\n(.*?)(?=\n      - |\Z)", body, re.S)
                self.assertIsNotNone(step)
                self.assertIn("continue-on-error: true", step.group(1))

    def test_the_gates_decide_through_the_script_and_read_labels_of_the_named_pull_request(self):
        for name, verdict, kind in (
            ("performance-gate", "performance_hard", "performance"),
            ("memory-gate", "memory_hard", "memory"),
        ):
            with self.subTest(job=name):
                body = job("_compare.yml", name)
                self.assertIn("if: always()", body)
                self.assertIn("needs: [compare]", body)
                self.assertIn(f"needs.compare.outputs.{verdict}", body)
                self.assertIn(f"tools/ci/compare_gate.py --kind {kind}", body)
                self.assertIn("PR_NUMBER: ${{ inputs.pr_number }}", body)
                self.assertRegex(body, r"permissions:\n\s+contents: read\n\s+pull-requests: read")
                self.assertNotIn("github.event.pull_request", body)

    def test_the_script_the_gates_call_exists(self):
        self.assertTrue((Path(__file__).resolve().parent / "compare_gate.py").is_file())


class TheOldCopiesAreGone(unittest.TestCase):
    """ci.yml does not run on pull requests, so the jobs in _ci-core.yml never ran."""

    def test_ci_core_no_longer_has_the_jobs_or_their_outputs(self):
        core = text("_ci-core.yml")
        for name in ("performance-compare", "memory-compare", "performance-gate", "memory-gate"):
            with self.subTest(job=name):
                self.assertNotIn(f"\n  {name}:", core)
        self.assertNotIn("performance_gate_result", core)
        self.assertNotIn("memory_gate_result", core)

    def test_the_aggregator_in_ci_yml_does_not_read_them(self):
        ci = text("ci.yml")
        self.assertNotIn("performance_gate_result", ci)
        self.assertNotIn("memory_gate_result", ci)
        self.assertNotIn("R_PERF_GATE", ci)
        self.assertNotIn("R_MEM_GATE", ci)


class TheManifestBumpStartsTheGate(unittest.TestCase):
    """GITHUB_TOKEN's pull requests start no run, so manifest-bump.yml dispatches one."""

    def test_the_dispatch_names_the_pull_request_it_opened(self):
        gate = job("manifest-bump.yml", "gate")
        self.assertIn('--ref "$BRANCH" -f pull_request="$PULL_REQUEST"', gate)
        self.assertRegex(gate, r"permissions:\n\s+actions: write\n\s+steps:")
        self.assertIn("needs.bump.outputs.pull_request != ''", gate)

    def test_the_release_grants_what_that_job_asks_for(self):
        # A called workflow that asks for more than its caller grants does not start at all.
        self.assertIn("actions: write", job("release.yml", "manifest-bump"))

    def test_the_gate_plans_it_as_a_pull_request_and_only_for_its_own_head_against_main(self):
        plan = job("pr-gate.yml", "plan")
        self.assertIn("INPUT_PULL_REQUEST: ${{ inputs.pull_request }}", plan)
        self.assertIn("HEAD_SHA: ${{ github.sha }}", plan)
        for refusal in (
            'if [ "$pr_base" != main ]; then',
            'if [ "$pr_head" != "$HEAD_SHA" ]; then',
        ):
            self.assertLess(plan.index(refusal), plan.index('PR_NUMBER="$INPUT_PULL_REQUEST"'))


if __name__ == "__main__":
    unittest.main()
