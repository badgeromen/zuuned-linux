import QtQuick
import QtTest
import Zuuned

// The update sheet: offer, download, ready, failed, and the update notices.
Item {
    id: host
    width: 1000
    height: 800

    Component {
        id: sheetComponent
        UpdateSheet {
            property var notices: []
            property var openedUrls: []
            property int restarts: 0
            openUrl: url => openedUrls = openedUrls.concat([url])
            onNotification: message => notices = notices.concat([message])
            onRestartRequested: restarts++
        }
    }

    TestCase {
        name: "UpdateSheet"
        when: windowShown

        function init() {
            UpdateService.reset()
            // The update QML itself stays warning-free (binding loops included).
            failOnWarning(/Update(ConsentCard|Sheet|Settings)\.qml/)
        }
        function make(props) {
            const sheet = createTemporaryObject(sheetComponent, host, props || {})
            verify(sheet)
            return sheet
        }
        function part(sheet, name) {
            const item = findChild(sheet.contentItem, name)
            verify(item, name)
            return item
        }
        function shownPart(sheet, name) {
            const item = part(sheet, name)
            verify(item.visible, name + " visible")
            return item
        }
        // Layouts place the buttons on the next polish: wait for it, then click.
        function settle(item) {
            tryVerify(() => {
                for (let p = item; p; p = p.parent) if (isPolishScheduled(p)) return false
                return true
            })
        }
        function click(sheet, name) {
            const item = shownPart(sheet, name)
            settle(item)
            mouseClick(item)
            return item
        }
        function offered(sheet, version) {
            UpdateService.offer(version || "0.3.0")
            tryCompare(sheet, "opened", true)
            compare(sheet.mode, "offer")
        }

        // ── Offer ──
        function test_offerOpensWhenOneIsPending() {
            const sheet = make()
            verify(!sheet.opened)
            offered(sheet)
            compare(part(sheet, "updateOfferTitle").text, "Zuuned 0.3.0 is out")
            const detail = part(sheet, "updateOfferDetail").text
            verify(detail.indexOf("0.2.0") >= 0, detail)
            verify(detail.indexOf("88.0 MB") >= 0, detail)
            const notes = part(sheet, "updateNotes")
            compare(notes.textFormat, Text.MarkdownText)
            verify(notes.text.indexOf("Faster syncs") >= 0)
            verify(shownPart(sheet, "updateInstall"))
            verify(shownPart(sheet, "updateLater"))
            verify(shownPart(sheet, "updateSkip"))
            verify(!part(sheet, "updateDownloadPage").visible)
        }

        function test_offerWaitsForOnboarding() {
            const sheet = make({ blocked: true })
            UpdateService.offer("0.3.0")
            wait(50)
            verify(!sheet.opened, "never over onboarding or the splash")
            sheet.blocked = false
            tryCompare(sheet, "opened", true)
        }

        function test_installStartsTheDownload() {
            const sheet = make()
            offered(sheet)
            click(sheet, "updateInstall")
            compare(UpdateService.count("install"), 1)
            verify(sheet.opened, "stays open for the progress")
        }

        function test_laterPutsTheOfferOff() {
            const sheet = make()
            offered(sheet)
            click(sheet, "updateLater")
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("dismissOffer"), 1)
            compare(UpdateService.count("skipVersion"), 0)
            compare(UpdateService.count("install"), 0)
        }

        function test_skipSkipsThisVersion() {
            const sheet = make()
            offered(sheet)
            click(sheet, "updateSkip")
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("skipVersion"), 1)
            compare(UpdateService.count("dismissOffer"), 0)
        }

        function test_closingWithoutAnAnswerIsLater() {
            const sheet = make()
            offered(sheet)
            keyClick(Qt.Key_Escape)
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("dismissOffer"), 1)
            UpdateService.offer("0.3.0")
            wait(50)
            verify(!sheet.opened, "not again this session for the same version")
            UpdateService.offer("0.3.1")
            tryCompare(sheet, "opened", true)
            compare(part(sheet, "updateOfferTitle").text, "Zuuned 0.3.1 is out")
            click(sheet, "updateSheetClose")
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("dismissOffer"), 2)
        }

        function test_autoInstallCheckbox() {
            UpdateService.consent = "on"
            const sheet = make()
            offered(sheet)
            const box = click(sheet, "updateAutoInstall")
            compare(UpdateService.autoInstall, true)
            verify(box.checked)
            UpdateService.autoInstall = false
            verify(!box.checked, "stays bound to the service")
            click(sheet, "updateAutoInstall")
            compare(UpdateService.autoInstall, true)
        }

        function test_autoInstallCheckboxNeedsAutomaticChecks() {
            UpdateService.consent = "off"
            const sheet = make()
            offered(sheet)
            verify(!part(sheet, "updateAutoInstall").visible)
        }

        function test_releaseNoteLinksAreThemedAnchors() {
            const sheet = make()
            offered(sheet)
            UpdateService.releaseNotes = "- [Full notes](https://example.invalid/notes?a=1&b=2)\n\n"
                + "**Full Changelog**: https://example.invalid/compare/v0.2.0...v0.3.0.\n\n"
                + "See <https://example.invalid/x> or [this](file:///etc/passwd)."
            const text = part(sheet, "updateNotes").text
            const style = '" style="color:' + Theme.pink + '">'
            verify(text.indexOf('<a href="https://example.invalid/notes?a=1&amp;b=2' + style + "Full notes</a>") >= 0, text)
            verify(text.indexOf('<a href="https://example.invalid/compare/v0.2.0...v0.3.0' + style
                                + "https://example.invalid/compare/v0.2.0...v0.3.0</a>.") >= 0,
                   "a bare URL leaves its full stop outside: " + text)
            verify(text.indexOf('<a href="https://example.invalid/x' + style + "https://example.invalid/x</a>") >= 0, text)
            verify(text.indexOf("[this](file:///etc/passwd)") >= 0, "other links stay as they are")
            verify(text.indexOf("**Full Changelog**") >= 0, "the rest stays Markdown")
        }

        function test_releaseNoteLinksOpenOnlyWebPages() {
            const sheet = make()
            offered(sheet)
            const notes = part(sheet, "updateNotes")
            notes.linkActivated("https://example.invalid/notes")
            notes.linkActivated("file:///etc/passwd")
            notes.linkActivated("javascript:alert(1)")
            compare(sheet.openedUrls.length, 1)
            compare(sheet.openedUrls[0], "https://example.invalid/notes")
        }

        // ── Not an installable AppImage ──
        function test_cannotInstallOffersTheDownloadPage() {
            UpdateService.canInstall = false
            UpdateService.installNote = "Zuuned isn't running as an AppImage it can replace."
            UpdateService.consent = "on"
            const sheet = make()
            offered(sheet)
            verify(!part(sheet, "updateInstall").visible, "no install button")
            verify(!part(sheet, "updateAutoInstall").visible)
            compare(shownPart(sheet, "updateInstallNote").text, UpdateService.installNote)
            click(sheet, "updateDownloadPage")
            compare(sheet.openedUrls.length, 1)
            compare(sheet.openedUrls[0], "https://example.invalid/releases/0.3.0")
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("install"), 0)
            compare(UpdateService.count("dismissOffer"), 1, "the link answers the offer")
        }

        // ── Download ──
        function test_downloadProgressAndCancel() {
            const sheet = make()
            offered(sheet)
            click(sheet, "updateInstall")
            UpdateService.offerPending = false
            UpdateService.state = "downloading"
            UpdateService.downloadedBytes = 12.3 * 1048576
            UpdateService.progress = 12.3 / 88
            compare(sheet.mode, "progress")
            verify(sheet.opened)
            compare(part(sheet, "updateProgressText").text, "12.3 of 88.0 MB")
            verify(part(sheet, "updateProgressTitle").text.indexOf("0.3.0") >= 0)
            compare(part(sheet, "updateSheetHeading").text, "UPDATING ZUUNED")
            verify(part(sheet, "updateCancel").enabled)
            verify(!part(sheet, "updateInstall").visible)
            click(sheet, "updateCancel")
            compare(UpdateService.count("cancel"), 1)
            UpdateService.state = "verifying"
            compare(part(sheet, "updateProgressTitle").text, "checking the download…")
            verify(!part(sheet, "updateCancel").enabled, "no cancel while it checks and installs")
        }

        function test_cancelBackToTheOfferKeepsItUp() {
            const sheet = make()
            offered(sheet)
            UpdateService.state = "downloading"
            UpdateService.state = "available"
            verify(sheet.opened)
            compare(sheet.mode, "offer")
        }

        function test_closingDuringDownloadLeavesItRunning() {
            const sheet = make()
            offered(sheet)
            click(sheet, "updateInstall")
            UpdateService.offerPending = false
            UpdateService.state = "downloading"
            keyClick(Qt.Key_Escape)
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("cancel"), 0)
            compare(UpdateService.count("dismissOffer"), 0)
        }

        // ── Ready ──
        function readyState(version) {
            UpdateService.latestVersion = version || "0.3.0"
            UpdateService.state = "ready"
            UpdateService.restartPending = true
        }

        function test_readyOpensAndRestarts() {
            const sheet = make()
            readyState()
            tryCompare(sheet, "opened", true)
            compare(part(sheet, "updateReadyTitle").text, "Zuuned 0.3.0 is ready — restart to use it")
            verify(part(sheet, "updateRestart").enabled)
            verify(!part(sheet, "updateRestartWait").visible)
            click(sheet, "updateRestart")
            compare(UpdateService.count("requestRestart"), 1)
            compare(sheet.restarts, 1, "the window is asked to close")
            tryCompare(sheet, "opened", false)
        }

        function test_noRestartWhileTheZuneIsInUse() {
            const sheet = make({ deviceBusy: true })
            readyState()
            tryCompare(sheet, "opened", true)
            const restart = shownPart(sheet, "updateRestart")
            verify(!restart.enabled)
            verify(shownPart(sheet, "updateRestartWait").text.indexOf("Zune") >= 0)
            click(sheet, "updateRestart")
            compare(UpdateService.count("requestRestart"), 0)
            compare(sheet.restarts, 0)
            verify(sheet.opened)
            sheet.deviceBusy = false
            verify(restart.enabled)
            verify(!part(sheet, "updateRestartWait").visible)
            click(sheet, "updateRestart")
            compare(UpdateService.count("requestRestart"), 1)
            compare(sheet.restarts, 1)
        }

        function test_refusedRestartKeepsTheWindow() {
            const sheet = make()
            readyState()
            tryCompare(sheet, "opened", true)
            UpdateService.restartPending = false   // the service says no
            click(sheet, "updateRestart")
            compare(UpdateService.count("requestRestart"), 1)
            compare(sheet.restarts, 0)
            verify(sheet.opened)
        }

        function test_readyOpensOncePerSession() {
            const sheet = make()
            readyState()
            tryCompare(sheet, "opened", true)
            click(sheet, "updateLater")
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("dismissOffer"), 0)
            UpdateService.restartPending = false
            UpdateService.restartPending = true
            wait(50)
            verify(!sheet.opened, "closed stays closed")
            sheet.show()
            tryCompare(sheet, "opened", true)
            compare(sheet.mode, "ready")
        }

        function test_downloadEndingInReadyCountsAsShown() {
            const sheet = make()
            offered(sheet)
            UpdateService.offerPending = false
            UpdateService.state = "downloading"
            UpdateService.state = "ready"
            UpdateService.restartPending = true
            compare(sheet.mode, "ready")
            keyClick(Qt.Key_Escape)
            tryCompare(sheet, "opened", false)
            UpdateService.restartPending = false
            UpdateService.restartPending = true
            wait(50)
            verify(!sheet.opened)
        }

        function test_automaticInstallEndsInTheReadySheet() {
            UpdateService.consent = "on"
            UpdateService.autoInstall = true
            const sheet = make()
            UpdateService.latestVersion = "0.3.0"
            UpdateService.state = "available"   // offerPending stays false: automatic
            UpdateService.state = "downloading"
            UpdateService.state = "verifying"
            wait(50)
            verify(!sheet.opened, "nothing to answer while it installs by itself")
            UpdateService.state = "ready"
            UpdateService.restartPending = true
            tryCompare(sheet, "opened", true)
            compare(sheet.mode, "ready")
        }

        // ── Failed ──
        function test_failedInstallShowsTheErrorAndRetries() {
            const sheet = make()
            offered(sheet)
            click(sheet, "updateInstall")
            UpdateService.offerPending = false
            UpdateService.state = "downloading"
            UpdateService.error = "The download didn't match the signed release."
            UpdateService.state = "failed"
            compare(sheet.mode, "failed")
            compare(part(sheet, "updateSheetHeading").text, "UPDATE FAILED")
            compare(shownPart(sheet, "updateError").text, UpdateService.error)
            click(sheet, "updateRetry")
            compare(UpdateService.count("install"), 2)
            click(sheet, "updateDismiss")
            tryCompare(sheet, "opened", false)
            compare(UpdateService.count("dismissOffer"), 0)
        }

        function test_idleClosesTheSheet() {
            const sheet = make()
            offered(sheet)
            UpdateService.offerPending = false
            UpdateService.latestVersion = ""
            UpdateService.state = "idle"
            tryCompare(sheet, "opened", false)
        }

        // ── Unsupported builds ──
        function test_unsupportedBuildsNeverOffer() {
            UpdateService.supported = false
            const sheet = make()
            UpdateService.offer("0.3.0")
            wait(50)
            verify(!sheet.opened)
        }

        // ── Notices ──
        function test_manualCheckUpToDate() {
            const sheet = make()
            UpdateService.state = "upToDate"
            UpdateService.checkFinished(true)
            compare(sheet.notices, ["zuuned is up to date"])
            UpdateService.checkFinished(false)
            compare(sheet.notices.length, 1, "automatic checks stay quiet")
        }

        function test_manualCheckFailed() {
            const sheet = make()
            UpdateService.state = "failed"
            UpdateService.error = "couldn't reach GitHub"
            UpdateService.checkFinished(true)
            compare(sheet.notices, ["couldn't reach GitHub"])
            UpdateService.checkFinished(false)
            compare(sheet.notices.length, 1)
            verify(!sheet.opened, "a failed check is only a notice")
        }

        function test_manualCheckShowsASkippedVersion() {
            const sheet = make()
            UpdateService.latestVersion = "0.3.0"
            UpdateService.state = "available"   // skipped earlier: not pending
            UpdateService.checkFinished(false)
            wait(50)
            verify(!sheet.opened)
            UpdateService.checkFinished(true)
            tryCompare(sheet, "opened", true)
            compare(sheet.mode, "offer")
        }

        function test_justUpdatedToast() {
            UpdateService.justUpdatedTo = "0.3.0"
            const sheet = make({ blocked: true })
            wait(50)
            compare(sheet.notices.length, 0, "not under the splash")
            compare(UpdateService.count("acknowledgeJustUpdated"), 0)
            sheet.blocked = false
            tryCompare(sheet, "notices", ["updated to zuuned 0.3.0"])
            compare(UpdateService.count("acknowledgeJustUpdated"), 1)
            compare(UpdateService.justUpdatedTo, "")
            sheet.blocked = true
            sheet.blocked = false
            wait(50)
            compare(sheet.notices.length, 1, "once")
        }

        function test_justUpdatedAtStartWithoutSplash() {
            UpdateService.justUpdatedTo = "0.3.0"
            const sheet = make()
            tryCompare(sheet, "notices", ["updated to zuuned 0.3.0"])
            compare(UpdateService.count("acknowledgeJustUpdated"), 1)
        }
    }
}
