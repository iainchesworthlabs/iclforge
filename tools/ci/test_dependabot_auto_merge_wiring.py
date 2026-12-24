"""Unit tests for how a Dependabot pull request gets into the merge queue.

stdlib only, like the other suites in tools/ci: these read the workflow file as text. The job is
icl-common-infra's reusable workflow, which holds the rules (a person's token and no fallback to
the Actions one, no major updates). What can go wrong here is the call: a token that is not the
person's, an ecosystem Dependabot updates that is left out, or a trigger for someone else's pull
request.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

GITHUB = Path(__file__).resolve().parents[2] / ".github"
WORKFLOW = GITHUB / "workflows" / "dependabot-auto-merge.yml"

# Dependabot's configuration names and the names dependabot/fetch-metadata reports.
METADATA_NAMES = {
    "github-actions": "github_actions",
    "npm": "npm_and_yarn",
}


def text() -> str:
    return WORKFLOW.read_text(encoding="utf-8")


def job() -> str:
    return text().split("\njobs:\n", 1)[1]


class TheSharedWorkflowIsCalledCorrectly(unittest.TestCase):
    def test_it_is_the_shared_workflow_at_a_full_commit(self):
        self.assertRegex(
            job(),
            r"uses: iainchesworthlabs/icl-common-infra/\.github/workflows/"
            r"dependabot-auto-merge\.yml@[0-9a-f]{40} # v\d",
        )

    def test_the_persons_token_is_passed_and_the_actions_token_is_not(self):
        # A bit set with the Actions token is inert under the merge queue.
        self.assertIn("MERGE_QUEUE_TOKEN: ${{ secrets.MERGE_QUEUE_TOKEN }}", job())
        for needle in ("secrets.GITHUB_TOKEN", "github.token", "secrets: inherit"):
            self.assertNotIn(needle, job())

    def test_the_queue_chooses_the_merge_method(self):
        self.assertIn('merge-method: ""', job())

    def test_every_ecosystem_dependabot_updates_may_merge_itself(self):
        config = (GITHUB / "dependabot.yml").read_text(encoding="utf-8")
        configured = set(re.findall(r'package-ecosystem: "([^"]+)"', config))
        match = re.search(r'ecosystems: "([^"]+)"', job())
        self.assertIsNotNone(match)
        self.assertEqual(
            {METADATA_NAMES.get(name, name) for name in configured}, set(match.group(1).split())
        )

    def test_only_dependabot_pull_requests_from_this_owner_get_here(self):
        self.assertIn("github.event.pull_request.user.login == 'dependabot[bot]'", job())
        self.assertIn("github.repository_owner == 'iainchesworthlabs'", job())

    def test_the_header_says_whose_token_and_where_to_store_it(self):
        header = text().split("\nname:", 1)[0]
        for needle in ("MERGE_QUEUE_TOKEN", "DEPENDABOT", "merge_group", "FAILS"):
            self.assertIn(needle, header)


if __name__ == "__main__":
    unittest.main()
