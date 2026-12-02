import QtQuick
import QtTest
import Zuuned

// The real Main.qml (offscreen, stub services): the consent card, the update
// sheet, the Settings hook, the toasts and the quit guard wired into the app
// window. The other services are minimal stubs, so each launch prints a few
// hundred of their warnings; two launches keep that bounded.
Item {
    TestCase {
        name: "MainUpdates"
        when: windowShown

        property var win: null

        function init() {
            UpdateService.reset()
            SyncEngine.isSyncing = false
            DeviceService.deviceWorkActive = false
            failOnWarning(/Update(ConsentCard|Sheet|Settings)\.qml/)
        }
        function cleanup() {
            if (win) win.destroy()
            win = null
            wait(0)
        }
        function launch() {
            const component = Qt.createComponent("Zuuned", "Main")
            compare(component.status, Component.Ready, component.errorString())
            win = component.createObject(null)
            verify(win, "Main.qml created")
            const app = {
                sheet: findChild(win, "updateSheet"),
                card: findChild(win, "updateConsentCard"),
                toast: findChild(win, "notificationStrip")
            }
            verify(app.sheet && app.card && app.toast)
            app.card.delay = 20
            return app
        }
        // The splash ends by itself after its animation; skip ahead.
        function endSplash() {
            let splash = null
            for (const child of win.contentItem.children)
                if (child.z === 300 && "sourceComponent" in child) splash = child
            verify(splash, "splash loader")
            splash.active = false
        }
        function quitGuard() {
            for (let i = 0; i < win.contentData.length; ++i) {
                const item = win.contentData[i]
                if (item && item.waiting !== undefined && typeof item.keepOpen === "function") return item
            }
            return null
        }
        function showHealthTab() {
            win.currentPage = "settings"
            let pivots = null
            const find = node => {
                if (pivots) return
                if (Array.isArray(node.tabs) && node.tabs.indexOf("Health") >= 0) { pivots = node; return }
                for (const child of node.children) find(child)
            }
            find(win.contentItem)
            verify(pivots, "settings tabs")
            pivots.current = "Health"
        }
        function readyToRestart() {
            UpdateService.latestVersion = "0.3.0"
            UpdateService.state = "ready"
            UpdateService.restartPending = true
        }

        function test_windowWiring() {
            const app = launch()

            // Nothing over the splash.
            verify(app.sheet.blocked, "blocked under the splash")
            UpdateService.offer("0.3.0")
            wait(100)
            verify(!app.sheet.opened && !app.card.shown)
            endSplash()
            tryCompare(app.sheet, "opened", true)
            tryCompare(app.card, "shown", true)

            // The card sits inside the window; its answer shows as a toast.
            const at = app.card.mapToItem(win.contentItem, 0, 0)
            verify(at.x >= 0 && at.y >= 0 && at.x + app.card.width <= win.width
                   && at.y + app.card.height <= win.height, "card inside the window")
            app.sheet.close()
            tryCompare(app.sheet, "opened", false)
            compare(UpdateService.count("dismissOffer"), 1)
            findChild(app.card, "updateConsentOn").clicked()
            compare(UpdateService.consent, "on")
            tryCompare(app.toast, "active", true)
            verify(app.toast.text.indexOf("once a day") >= 0, app.toast.text)

            // A manual check's answer is a toast too.
            UpdateService.state = "upToDate"
            UpdateService.checkFinished(true)
            compare(app.toast.text, "zuuned is up to date")

            // Settings → Health → Updates opens the sheet in this window.
            UpdateService.offer("0.3.0")
            showHealthTab()
            const open = findChild(win, "updateOpenSheet")
            verify(open)
            tryCompare(open, "visible", true)
            open.clicked()
            tryCompare(app.sheet, "opened", true)
            app.sheet.close()
            tryCompare(app.sheet, "opened", false)

            // Ready, but the user keeps the window open through the quit
            // guard: the restart is called off.
            readyToRestart()
            tryCompare(app.sheet, "opened", true)
            app.sheet.close()
            DeviceService.deviceWorkActive = true
            win.close()
            const guard = quitGuard()
            verify(guard, "quit guard")
            tryCompare(guard, "opened", true)
            verify(win.visible, "the Zune keeps the window")
            guard.close()   // "keep open"
            tryCompare(guard, "opened", false)
            compare(UpdateService.count("cancelRestart"), 1)
            verify(win.visible)

            // Onboarding hides the prompts again.
            win.showOnboarding = true
            verify(app.sheet.blocked)
        }

        function test_restartWaitsForTheZuneThenClosesTheWindow() {
            UpdateService.justUpdatedTo = "0.2.9"
            const app = launch()
            wait(50)
            compare(UpdateService.count("acknowledgeJustUpdated"), 0, "not under the splash")
            endSplash()
            tryCompare(app.toast, "text", "updated to zuuned 0.2.9")
            compare(UpdateService.count("acknowledgeJustUpdated"), 1)

            SyncEngine.isSyncing = true
            readyToRestart()
            tryCompare(app.sheet, "opened", true)
            verify(app.sheet.deviceBusy, "a sync is running")
            const restart = findChild(app.sheet.contentItem, "updateRestart")
            verify(!restart.enabled)
            SyncEngine.isSyncing = false
            DeviceService.deviceWorkActive = true
            verify(!restart.enabled, "other Zune work counts too")
            DeviceService.deviceWorkActive = false
            verify(restart.enabled)
            restart.clicked()
            compare(UpdateService.count("requestRestart"), 1)
            tryCompare(win, "visible", false)
            compare(UpdateService.count("cancelRestart"), 0)
        }
    }
}
