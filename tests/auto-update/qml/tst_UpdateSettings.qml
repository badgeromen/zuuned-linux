import QtQuick
import QtTest
import Zuuned

// Settings → Health → Updates, alone and inside the real Settings page.
Item {
    id: host
    width: 1100
    height: 900

    Component {
        id: settingsComponent
        UpdateSettings {
            width: 700
            property var openedUrls: []
            property int sheetRequests: 0
            openUrl: url => openedUrls = openedUrls.concat([url])
            onSheetRequested: sheetRequests++
        }
    }
    Component {
        id: pageComponent
        SettingsPage {
            property int sheetRequests: 0
            onUpdateSheetRequested: sheetRequests++
        }
    }

    TestCase {
        name: "UpdateSettings"
        when: windowShown

        function init() {
            UpdateService.reset()
            // The update QML itself stays warning-free (binding loops included).
            failOnWarning(/Update(ConsentCard|Sheet|Settings)\.qml/)
        }
        function make() {
            const block = createTemporaryObject(settingsComponent, host)
            verify(block)
            return block
        }
        function part(item, name) {
            const found = findChild(item, name)
            verify(found, name)
            return found
        }
        function texts(item) {
            const out = []
            const walk = node => {
                if (typeof node.text === "string") out.push(node.text)
                for (const child of node.children) walk(child)
            }
            walk(item)
            return out.join(" | ")
        }
        // Layouts place newly shown buttons on the next polish: wait, then click.
        function click(item, name) {
            const target = part(item, name)
            verify(target.visible, name + " visible")
            tryVerify(() => {
                for (let p = target; p; p = p.parent) if (isPolishScheduled(p)) return false
                return true
            })
            mouseClick(target)
            return target
        }
        function shows(item, name) {
            return part(item, name).visible
        }

        function test_currentVersion() {
            const block = make()
            compare(part(block, "updateCurrentVersion").text, "You have Zuuned 0.2.0.")
        }

        function test_unsupportedBuildSaysWhereUpdatesComeFrom() {
            UpdateService.supported = false
            const block = make()
            verify(shows(block, "updateUnsupported"))
            const note = part(block, "updateUnsupported").text
            verify(note.indexOf("doesn't update itself") >= 0 && note.indexOf("GitHub") >= 0, note)
            verify(!shows(block, "updateChecksSwitch"))
            verify(!shows(block, "updateInstallSwitch"))
            verify(!shows(block, "updateCheckNow"))
        }

        function test_automaticChecksSwitch() {
            const block = make()
            verify(!shows(block, "updateUnsupported"))
            const checks = part(block, "updateChecksSwitch")
            verify(checks.visible && !checks.on, "unanswered reads as off")
            click(block, "updateChecksSwitch")
            compare(UpdateService.consent, "on")
            verify(checks.on)
            click(block, "updateChecksSwitch")
            compare(UpdateService.consent, "off")
            verify(!checks.on)
        }

        function test_automaticInstallsNeedChecksAndAnAppImage() {
            const block = make()
            const installs = part(block, "updateInstallSwitch")
            verify(!installs.enabled, "checks are off")
            click(block, "updateInstallSwitch")
            compare(UpdateService.autoInstall, false)
            UpdateService.consent = "on"
            verify(installs.enabled)
            click(block, "updateInstallSwitch")
            compare(UpdateService.autoInstall, true)
            verify(installs.on)
            click(block, "updateInstallSwitch")
            compare(UpdateService.autoInstall, false)
            UpdateService.autoInstall = true
            UpdateService.consent = "off"
            verify(!installs.enabled && !installs.on, "off with the checks")
        }

        function test_cannotInstallExplainsWhy() {
            UpdateService.consent = "on"
            UpdateService.canInstall = false
            UpdateService.installNote = "Zuuned isn't running as an AppImage it can replace."
            const block = make()
            verify(!part(block, "updateInstallSwitch").enabled)
            verify(texts(part(block, "updateInstallLabel")).indexOf(UpdateService.installNote) >= 0)
        }

        function test_checkNow() {
            const block = make()
            const button = part(block, "updateCheckNow")
            verify(button.visible && button.enabled)
            verify(texts(part(block, "updateStatus")).indexOf("never checked") >= 0)
            click(block, "updateCheckNow")
            compare(UpdateService.count("checkNow"), 1)
            UpdateService.state = "checking"
            verify(!button.enabled, "one check at a time")
            verify(texts(part(block, "updateStatus")).indexOf("checking…") >= 0)
            UpdateService.state = "upToDate"
            UpdateService.lastChecked = new Date()
            verify(button.enabled)
            const status = texts(part(block, "updateStatus"))
            verify(status.indexOf("you're up to date") >= 0, status)
            verify(status.indexOf("last checked today") >= 0, status)
        }

        function test_availableOpensTheSheet() {
            const block = make()
            UpdateService.offer("0.3.0")
            verify(texts(part(block, "updateStatus")).indexOf("zuuned 0.3.0 is available") >= 0)
            verify(!shows(block, "updateSettingsDownloadPage"))
            click(block, "updateOpenSheet")
            compare(block.sheetRequests, 1)
        }

        function test_cannotInstallLinksTheDownloadPage() {
            UpdateService.canInstall = false
            const block = make()
            UpdateService.offer("0.3.0")
            click(block, "updateSettingsDownloadPage")
            compare(block.openedUrls, ["https://example.invalid/releases/0.3.0"])
            compare(UpdateService.count("install"), 0)
        }

        function test_downloadProgress() {
            const block = make()
            UpdateService.latestVersion = "0.3.0"
            UpdateService.downloadSize = 88 * 1048576
            UpdateService.downloadedBytes = 44 * 1048576
            UpdateService.progress = 0.5
            UpdateService.state = "downloading"
            verify(shows(block, "updateSettingsProgress"))
            const status = texts(part(block, "updateStatus"))
            verify(status.indexOf("downloading zuuned 0.3.0 · 44.0 of 88.0 MB") >= 0, status)
            verify(!part(block, "updateCheckNow").enabled)
        }

        function test_readyAsksForARestart() {
            const block = make()
            UpdateService.latestVersion = "0.3.0"
            UpdateService.state = "ready"
            UpdateService.restartPending = true
            verify(texts(part(block, "updateStatus")).indexOf("ready · restart") >= 0)
            click(block, "updateOpenSheet")
            compare(block.sheetRequests, 1)
        }

        function test_failedShowsTheError() {
            const block = make()
            UpdateService.error = "couldn't reach GitHub"
            UpdateService.state = "failed"
            const status = part(block, "updateStatus")
            verify(texts(status).indexOf("couldn't reach GitHub") >= 0)
            compare(status.labelColor, Theme.warning)
            verify(part(block, "updateCheckNow").enabled, "try again from here")
        }

        // The block in the real Settings page, Health tab, next to About.
        function test_settingsPageHealthTabHoldsTheBlock() {
            // The page's other services are minimal stubs: expect warnings.
            const page = createTemporaryObject(pageComponent, host, { width: 1000, height: 880 })
            verify(page)
            let pivots = null
            const find = node => {
                if (pivots) return
                if (Array.isArray(node.tabs) && node.tabs.indexOf("Health") >= 0) { pivots = node; return }
                for (const child of node.children) find(child)
            }
            find(page)
            verify(pivots, "settings tabs")
            const block = part(page, "updateSettings")
            pivots.current = "Health"
            tryCompare(block, "visible", true)
            UpdateService.offer("0.3.0")
            const open = part(block, "updateOpenSheet")
            verify(open.visible)
            open.clicked()   // the block may sit below the fold of the page
            compare(page.sheetRequests, 1, "Settings passes the request on to Main.qml")
        }
    }
}
