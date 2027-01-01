import QtQuick
import QtTest

import ForgeGui

// The switch for the Tracy profiler in Preferences (apps/shared/profiling).
TestCase {
    id: testCase
    name: "Profiling"
    when: windowShown

    Component { id: mainWindowComponent; Main {} }

    function test_theProfilerIsOnOnlyWhileTheSwitchIs() {
        const win = createTemporaryObject(mainWindowComponent, testCase);
        verify(win !== null);
        win.prefsDialog.open();
        tryVerify(() => win.prefsDialog.opened);
        const check = findChild(win.prefsDialog.contentItem, "prefsProfiling");
        const status = findChild(win.prefsDialog.contentItem, "prefsProfilingStatus");
        verify(check !== null && status !== null);
        compare(check.checked, false);
        compare(check.enabled, profilingSetting.available);
        if (!profilingSetting.available) {
            verify(status.text.length > 0);
            return;
        }

        check.click();
        verify(profilingSetting.on);
        verify(check.checked);
        verify(status.text.indexOf("127.0.0.1") > 0, status.text);

        check.click();
        verify(!profilingSetting.on);
        verify(!check.checked);
        verify(status.text.length > 0);
    }
}
