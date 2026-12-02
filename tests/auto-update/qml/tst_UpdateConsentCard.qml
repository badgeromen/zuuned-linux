import QtQuick
import QtTest
import Zuuned

// The one-time "check for updates?" card.
Item {
    id: host
    width: 900
    height: 700

    Component {
        id: cardComponent
        UpdateConsentCard {
            property var notices: []
            delay: 40
            onNotification: message => notices = notices.concat([message])
        }
    }

    TestCase {
        name: "UpdateConsentCard"
        when: windowShown

        function init() {
            UpdateService.reset()
            // The update QML itself stays warning-free (binding loops included).
            failOnWarning(/Update(ConsentCard|Sheet|Settings)\.qml/)
        }
        function make(props) {
            const card = createTemporaryObject(cardComponent, host, props || {})
            verify(card)
            return card
        }
        function part(card, name) {
            const item = findChild(card, name)
            verify(item, name)
            return item
        }

        function test_showsAfterAShortWait() {
            const card = make()
            verify(!card.shown, "not at once")
            tryCompare(card, "shown", true)
            tryCompare(card, "opacity", 1)
            verify(card.visible)
        }

        function test_waitsForOnboardingAndTheSplash() {
            const card = make({ blocked: true })
            wait(150)
            verify(!card.shown && !card.visible, "hidden while blocked")
            card.blocked = false
            verify(!card.shown, "the wait starts once nothing is in the way")
            tryCompare(card, "shown", true)
            card.blocked = true
            verify(!card.shown, "onboarding again hides it")
        }

        function test_unsupportedBuildsNeverAsk() {
            UpdateService.supported = false
            const card = make()
            wait(150)
            verify(!card.shown)
            tryCompare(card, "visible", false)
        }

        function test_answeredConsentNeverAsks_data() {
            return [{ tag: "on", consent: "on" }, { tag: "off", consent: "off" }]
        }
        function test_answeredConsentNeverAsks(data) {
            UpdateService.consent = data.consent
            const card = make()
            wait(150)
            verify(!card.shown)
        }

        function test_checkForUpdatesTurnsChecksOn() {
            const card = make()
            tryCompare(card, "opacity", 1)
            mouseClick(part(card, "updateConsentOn"))
            compare(UpdateService.consent, "on")
            verify(!card.shown, "answered: the card goes")
            compare(card.notices.length, 1)
            verify(card.notices[0].indexOf("once a day") >= 0, card.notices[0])
            compare(UpdateService.calls.length, 0, "answering checks nothing by itself")
        }

        function test_notNowTurnsChecksOffAndPointsToSettings() {
            const card = make()
            tryCompare(card, "opacity", 1)
            mouseClick(part(card, "updateConsentOff"))
            compare(UpdateService.consent, "off")
            verify(!card.shown)
            compare(card.notices.length, 1)
            verify(card.notices[0].indexOf("settings") >= 0, card.notices[0])
        }

        function test_closeHidesItForThisSessionOnly() {
            const card = make()
            tryCompare(card, "opacity", 1)
            mouseClick(part(card, "updateConsentHide"))
            verify(!card.shown)
            compare(UpdateService.consent, "ask", "no answer was given")
            compare(card.notices.length, 0)
        }

        function test_copySaysWhatItSendsAndThatNothingInstallsAlone() {
            const card = make()
            const texts = []
            const walk = item => {
                if (item.text !== undefined && typeof item.text === "string") texts.push(item.text)
                for (const child of item.children) walk(child)
            }
            walk(card)
            const all = texts.join(" ")
            verify(all.indexOf("Check for updates?") >= 0)
            verify(all.indexOf("GitHub") >= 0)
            verify(all.indexOf("nothing") >= 0 && all.indexOf("library") >= 0, all)
            verify(all.indexOf("until you say so") >= 0, all)
            verify(all.indexOf("Settings") >= 0, all)
        }
    }
}
