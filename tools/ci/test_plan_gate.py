"""Unit tests for plan_gate.py: what the PR gate builds for a given change."""

from __future__ import annotations

import contextlib
import io
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import plan_gate as gate


def plan(*paths: str) -> dict[str, str]:
    return gate.plan(list(paths))


class DocsOnly(unittest.TestCase):
    def test_markdown_and_docs_tree_skip_the_build(self):
        got = plan("docs/library/index.md", "CHANGELOG.md", "ROADMAP.md")
        self.assertEqual((got["docs_only"], got["build"], got["gui"]), ("true", "false", "false"))

    def test_the_product_pages_are_docs(self):
        got = plan("product-pages/pages/index.html", "product-pages/theme.css")
        self.assertEqual((got["docs_only"], got["build"]), ("true", "false"))

    def test_generated_snippets_and_assets_are_docs(self):
        got = plan("docs-snippets/generated/platform-linux.md", "assets/icon/iclforge-icon.svg")
        self.assertEqual((got["docs_only"], got["build"]), ("true", "false"))

    def test_root_docs_files(self):
        got = plan("LICENSE", "mkdocs.yml")
        self.assertEqual(got["docs_only"], "true")


class BuildRelevant(unittest.TestCase):
    def test_library_change_builds_without_the_gui(self):
        got = plan("libs/ac4/src/decoder/decoder.cpp", "libs/ac4/tests/decoder/test_decoder.cpp")
        self.assertEqual((got["build"], got["gui"], got["docs_only"]), ("true", "false", "false"))

    def test_cli_change_builds_without_the_gui(self):
        got = plan("apps/forge/cli/src/commands/decode.cpp")
        self.assertEqual((got["build"], got["gui"]), ("true", "false"))

    def test_gui_trees_pull_qt_in(self):
        for path in (
            "apps/forge/gui/assets/qml/Main.qml",
            "apps/hearth/ui/assets/qml/Main.qml",
            "apps/crucible/src/engine.cpp",
            "apps/shared/media/src/settings.cpp",
            "apps/hearth/engine/tests/test_engine.cpp",
            "cmake/icl/FindQt6.cmake",
        ):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual((got["build"], got["gui"]), ("true", "true"))

    def test_top_level_build_files_pull_qt_in(self):
        for path in ("CMakeLists.txt", "CMakePresets.json", "vcpkg.json"):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["gui"], "true")

    def test_tests_cmake_list_alone_does_not_pull_qt_in(self):
        got = plan("tests/CMakeLists.txt")
        self.assertEqual((got["build"], got["gui"]), ("true", "false"))

    def test_fixtures_and_gate_scripts_build(self):
        for path in (
            "testdata/audio/reference_51.wav",
            "tools/checks/compare_wav.py",
            "libs/ac3/fuzz/seeds/fuzz_scan/x.bin",
            "tools/fuzz/run.sh",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["build"], "true")

    def test_examples_build_but_python_examples_do_not(self):
        self.assertEqual(plan("examples/encode_wav.cpp")["build"], "true")
        self.assertEqual(plan("examples/python/encode.py")["build"], "false")

    def test_mixed_docs_and_code_builds(self):
        got = plan("docs/library/index.md", "libs/ac3/src/x.cpp")
        self.assertEqual((got["build"], got["docs_only"]), ("true", "false"))


class NotBuiltByTheLinuxGate(unittest.TestCase):
    """Lanes the Linux gate cannot exercise wait for the post-merge run."""

    def test_platform_and_language_trees(self):
        for path in (
            "firmware/esp-idf/iclforge/component.c",
            "firmware/esphome/x.yaml",
            "firmware/hearth-sink/main/hearth_sink.cpp",
            "apps/demos/android/app/build.gradle.kts",
            "apps/demos/wasm/main.cpp",
            "firmware/baremetal/probe.cpp",
            "bindings/python/src/iclforge/__init__.py",
            "bindings/rust/iclforge/src/lib.rs",
            "bindings/js/package.json",
            "packaging/conan/conanfile.py",
            "requirements/requirements-lint.txt",
            "apps/crucible/linux/tray-vm/guest/provision.sh",
        ):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual((got["build"], got["docs_only"]), ("false", "false"))

    def test_root_config_files(self):
        for path in (
            ".gitignore",
            ".clang-tidy",
            "ruff.toml",
            "sonar-project.properties",
            "tsan.supp",
        ):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual(
                    (got["build"], got["gui"], got["docs_only"]), ("false", "false", "false")
                )

    def test_tooling_that_static_checks_already_test(self):
        for path in ("tools/ci/plan_gate.py", "tools/hearth/ota.py", "tools/release/x.py"):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["build"], "false")

    def test_other_workflows_are_linted_not_built(self):
        got = plan(
            ".github/workflows/fuzz.yml", ".github/dependabot.yml", ".github/branch-protection.md"
        )
        self.assertEqual(got["build"], "false")


class GateMachinery(unittest.TestCase):
    """A change to the gate itself is proven by running all of it."""

    def test_gate_files_build_everything(self):
        for path in (
            ".github/workflows/pr-gate.yml",
            ".github/workflows/_compare.yml",
            ".github/workflows/_static.yml",
            ".github/workflows/_toolchain-versions.yml",
            ".github/actions/build-leg/action.yml",
            ".github/actions/opus-tarball/action.yml",
            ".github/toolchain-versions.json",
        ):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual((got["build"], got["gui"]), ("true", "true"))


class Machinery(unittest.TestCase):
    """A change to the gate is also proven on Windows, which a pull request skips."""

    def test_gate_files_set_it(self):
        for path in (
            ".github/workflows/pr-gate.yml",
            ".github/workflows/_compare.yml",
            ".github/actions/build-leg/action.yml",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["machinery"], "true")

    def test_ordinary_changes_do_not(self):
        for path in (
            "libs/ac3/src/x.cpp",
            "docs/a.md",
            ".github/workflows/fuzz.yml",
            "bindings/python/x.py",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["machinery"], "false")

    def test_one_gate_file_among_others_is_enough(self):
        got = plan("libs/ac3/src/x.cpp", ".github/workflows/_static.yml")
        self.assertEqual(got["machinery"], "true")

    def test_full_runs_do_not_need_it(self):
        self.assertEqual(gate.plan([], force_all=True)["machinery"], "false")


class Conservative(unittest.TestCase):
    def test_the_esp32_profiles_are_planned_for_what_they_are_configured_from(self):
        for path in (
            "firmware/hearth-sink/profiles.json",
            "firmware/hearth-sink/sdkconfig.sendspin",
            "firmware/hearth-sink/main/Kconfig.projbuild",
            "firmware/esp-idf/iclforge/Kconfig",
            "tools/hearth/sink_profile.py",
            ".github/workflows/_profiles.yml",
        ):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual(got["esp"], "true")
                self.assertEqual(got["esp_reason"], path)

    def test_the_esp32_profiles_are_not_planned_for_what_they_do_not_read(self):
        for path in (
            "libs/ac3/src/decoder/decoder.cpp",
            "apps/forge/cli/main.cpp",
            "tools/hearth/board_suite.py",
            "firmware/hearth-sink/README.md",
            "docs/platforms/bare-metal/build-profiles.md",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["esp"], "false")

    def test_the_esp32_profiles_are_planned_for_a_full_run_and_for_no_list(self):
        self.assertEqual(gate.plan([], force_all=True)["esp"], "true")
        self.assertEqual(gate.plan([])["esp"], "true")

    def test_the_esp32_image_is_planned_for_what_is_compiled_into_it(self):
        # What the profiles are configured from, and the libraries the sinks link: a header-only
        # change to libs/device (the zone table, the preferences' registry) is 12 KB of a 4 MB
        # C6's image.
        for path in (
            "firmware/hearth-sink/main/hearth_sink.cpp",
            "firmware/esp-idf/iclforge/ui/iclforge_ui.js",
            "firmware/hearth-sink/profiles.json",
            "libs/device/include/iclforge/time_zone_data.hpp",
            "libs/ac3/src/decoder/decoder.cpp",
            "cmake/IclforgeTests.cmake",
            "external/time-filter/filter.hpp",
            ".github/workflows/_profiles.yml",
            ".github/workflows/_esp_size.yml",
        ):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual(got["esp_size"], "true")
                self.assertEqual(got["esp_size_reason"], path)

    def test_the_esp32_image_is_not_planned_for_what_is_not_in_it(self):
        for path in (
            "libs/ac3/tests/test_decoder.cpp",
            "libs/device/tests/test_wall_clock.cpp",
            "libs/ac3/fuzz/fuzz_decoder.cpp",
            "apps/forge/cli/main.cpp",
            "tools/hearth/board_suite.py",
            "firmware/hearth-sink/README.md",
            "docs/platforms/bare-metal/build-profiles.md",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["esp_size"], "false")

    def test_the_esp32_image_is_planned_for_a_full_run_and_for_no_list(self):
        self.assertEqual(gate.plan([], force_all=True)["esp_size"], "true")
        self.assertEqual(gate.plan([])["esp_size"], "true")
        self.assertEqual(gate.plan(["docs/a.md"])["esp_size"], "false")

    def test_one_esp_path_among_others_is_enough_and_docs_only_is_not(self):
        got = gate.plan(["docs/a.md", "firmware/hearth-sink/profiles.json", "libs/ac3/x.cpp"])
        self.assertEqual(got["esp"], "true")
        self.assertEqual(gate.plan(["firmware/hearth-sink/README.md"])["docs_only"], "true")

    def test_unknown_path_builds_everything(self):
        got = plan("brand-new-dir/thing.bin")
        self.assertEqual((got["build"], got["gui"]), ("true", "true"))

    def test_one_unknown_path_among_docs_is_enough(self):
        got = plan("docs/a.md", "brand-new-dir/thing.bin")
        self.assertEqual((got["build"], got["gui"], got["docs_only"]), ("true", "true", "false"))

    def test_empty_list_builds_everything(self):
        got = gate.plan([])
        self.assertEqual((got["build"], got["gui"], got["docs_only"]), ("true", "true", "false"))

    def test_blank_lines_are_ignored(self):
        got = gate.plan(["", "  ", "docs/a.md"])
        self.assertEqual(got["docs_only"], "true")

    def test_force_all(self):
        got = gate.plan(["docs/a.md"], force_all=True)
        self.assertEqual((got["build"], got["gui"], got["docs_only"]), ("true", "true", "false"))


class QueueMode(unittest.TestCase):
    def test_a_library_change_builds_qt_in_the_queue(self):
        got = gate.plan(["libs/ac3/src/x.cpp"], gui_on_build=True)
        self.assertEqual((got["build"], got["gui"]), ("true", "true"))
        self.assertIn("merge queue", got["gui_reason"])

    def test_a_change_that_does_not_build_stays_off(self):
        got = gate.plan(["docs/a.md"], gui_on_build=True)
        self.assertEqual((got["build"], got["gui"]), ("false", "false"))
        got = gate.plan(["bindings/python/x.py"], gui_on_build=True)
        self.assertEqual((got["build"], got["gui"]), ("false", "false"))


class Abi(unittest.TestCase):
    """Whether a queue entry also runs the ABI gate."""

    def test_the_libraries_and_what_sets_their_exports_ask_for_it(self):
        for path in (
            "libs/ac3/src/x.cpp",
            "libs/capi/include/iclforge_c/iclforge.h",
            "cmake/IclforgeLibrary.cmake",
            "CMakePresets.json",
            "tools/ci/abi-allowlist/libiclforge_ac3.so.txt",
            "tools/ci/abi-suppressions.ini",
            "tools/ci/abi_base.py",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["abi"], "true")

    def test_other_changes_do_not(self):
        for path in (
            "libs/ac3/tests/core/test_x.cpp",
            "apps/forge/cli/src/commands/decode.cpp",
            "bindings/python/x.py",
            "docs/library/api-stability.md",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["abi"], "false")

    def test_a_change_to_the_gate_is_proven_by_the_workflow(self):
        self.assertEqual(plan(".github/workflows/_abi.yml")["machinery"], "true")


class Compare(unittest.TestCase):
    """Whether a queue entry also runs the performance and memory comparisons."""

    def test_a_change_under_libs_asks_for_them(self):
        for path in (
            "libs/ac3/src/x.cpp",
            "libs/ac4/src/decoder/decoder.cpp",
            "libs/audio/include/y.hpp",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["compare"], "true")

    def test_vendored_code_is_held_to_what_src_was(self):
        got = plan("external/time-filter/sendspin_time_filter.cpp")
        self.assertEqual((got["build"], got["gui"], got["compare"]), ("true", "false", "true"))

    def test_one_library_path_among_others_is_enough(self):
        got = plan("docs/a.md", "apps/forge/cli/src/x.cpp", "libs/ac3/src/x.cpp")
        self.assertEqual(got["compare"], "true")

    def test_changes_that_cannot_alter_the_library_do_not(self):
        for path in (
            "tests/forge/test_x.cpp",
            "libs/ac3/tests/core/test_x.cpp",
            "libs/ac3/fuzz/fuzz_scan.cpp",
            "libs/ac3/fuzz/CMakeLists.txt",
            "apps/forge/cli/src/commands/decode.cpp",
            "apps/forge/gui/assets/qml/Main.qml",
            "cmake/Compiler.cmake",
            "CMakeLists.txt",
            "tools/checks/x.py",
            "bindings/python/x.py",
        ):
            with self.subTest(path=path):
                self.assertEqual(plan(path)["compare"], "false")

    def test_documentation_under_src_is_still_documentation(self):
        got = plan("libs/ac4/ERRATA.md")
        self.assertEqual((got["docs_only"], got["compare"]), ("true", "false"))

    def test_the_gates_own_machinery_does_not(self):
        self.assertEqual(plan(".github/workflows/pr-gate.yml")["compare"], "false")

    def test_a_full_run_and_an_empty_list_do_not(self):
        self.assertEqual(gate.plan(["libs/ac3/src/x.cpp"], force_all=True)["compare"], "false")
        self.assertEqual(gate.plan([])["compare"], "false")

    def test_the_queue_mode_asks_the_same_question(self):
        self.assertEqual(gate.plan(["libs/ac3/src/x.cpp"], gui_on_build=True)["compare"], "true")
        self.assertEqual(
            gate.plan(["apps/forge/cli/src/x.cpp"], gui_on_build=True)["compare"], "false"
        )


class ProjectTable(unittest.TestCase):
    """What the gate builds follows the rows of tools/checks/projects.json (C7-6)."""

    def test_the_projects_no_linux_lane_builds_are_the_bindings_the_firmware_and_the_demos(self):
        not_built = {
            p.name for p in gate.TABLE.projects.values() if not gate.BUILT_LANES & set(p.lanes)
        }
        self.assertEqual(
            not_built,
            {
                "demo-android",
                "hearth-android",
                "demo-wasm",
                "python",
                "rust",
                "js",
                "esp-idf",
                "hearth-sink",
                "crypto-bench",
                "truehd-probe",
                "esphome",
                "baremetal",
            },
        )

    def test_a_header_of_the_device_library_is_built_without_the_gui(self):
        # libs/device is a library the ESP component, Hearth's engine and its own tests use: it
        # builds on the desktop lanes and is held to the comparisons, as the other libraries are.
        for name in ("block_ring", "firmware_image"):
            with self.subTest(header=name):
                got = plan(f"libs/device/include/iclforge/{name}.hpp")
                wanted = ("true", "false", "true")
                self.assertEqual((got["build"], got["gui"], got["compare"]), wanted)

    def test_the_media_code_ac4s_tests_compile_in_is_built_with_the_gui(self):
        # The table's one exception: a file it reaches is in a GUI tree on its own account.
        got = plan("apps/shared/media/src/ac4_object_render.hpp")
        self.assertEqual((got["build"], got["gui"]), ("true", "true"))

    def test_a_header_no_excused_edge_reaches_stays_unbuilt(self):
        got = plan("firmware/esp-idf/iclforge/include/iclforge/access_units.hpp")
        self.assertEqual((got["build"], got["gui"]), ("false", "false"))

    def test_the_examples_and_the_cross_project_tests_build_without_qt(self):
        for path in ("examples/mux_mp4.cpp", "tests/support/helpers.cpp"):
            with self.subTest(path=path):
                got = plan(path)
                self.assertEqual((got["build"], got["gui"]), ("true", "false"))

    def test_the_library_kinds_ask_for_the_comparisons(self):
        self.assertEqual(plan("libs/ac4/src/decoder/decoder.cpp")["compare"], "true")
        self.assertEqual(plan("external/time-filter/filter.cpp")["compare"], "true")
        self.assertEqual(plan("apps/forge/cli/src/main.cpp")["compare"], "false")


class Reason(unittest.TestCase):
    def test_names_the_first_path_that_forced_the_build(self):
        got = plan("docs/a.md", "libs/ac3/src/x.cpp", "libs/ac3/src/y.cpp")
        self.assertIn("libs/ac3/src/x.cpp", got["reason"])

    def test_names_the_path_that_pulled_qt_in(self):
        got = plan("libs/ac3/src/x.cpp", "apps/forge/gui/assets/qml/Main.qml")
        self.assertIn("apps/forge/gui/assets/qml/Main.qml", got["gui_reason"])

    def test_docs_only_reason(self):
        self.assertIn("documentation", plan("docs/a.md")["reason"])


class Cli(unittest.TestCase):
    def run_main(self, argv, stdin_text):
        out, err = io.StringIO(), io.StringIO()
        old_stdin = sys.stdin
        sys.stdin = io.StringIO(stdin_text)
        try:
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                rc = gate.main(["plan_gate.py", *argv])
        finally:
            sys.stdin = old_stdin
        return rc, out.getvalue(), err.getvalue()

    def test_prints_github_output_lines(self):
        rc, out, _ = self.run_main([], "libs/ac3/src/x.cpp\n")
        self.assertEqual(rc, 0)
        lines = dict(line.split("=", 1) for line in out.splitlines())
        self.assertEqual(lines["build"], "true")
        self.assertEqual(lines["gui"], "false")
        self.assertEqual(lines["docs_only"], "false")

    def test_every_output_line_is_a_key_value_pair(self):
        # $GITHUB_OUTPUT is line-oriented: a stray line would be a parse error.
        _, out, _ = self.run_main([], "libs/ac3/src/x.cpp\nbrand-new-dir/thing.bin\n")
        keys = [line.split("=", 1)[0] for line in out.splitlines()]
        self.assertEqual(
            keys,
            [
                "build",
                "gui",
                "docs_only",
                "machinery",
                "compare",
                "abi",
                "esp",
                "esp_size",
                "reason",
                "gui_reason",
                "esp_reason",
                "esp_size_reason",
            ],
        )

    def test_force_all_ignores_stdin(self):
        rc, out, _ = self.run_main(["--force-all"], "docs/a.md\n")
        self.assertEqual(rc, 0)
        self.assertIn("build=true", out.splitlines())
        self.assertIn("gui=true", out.splitlines())


if __name__ == "__main__":
    unittest.main()
