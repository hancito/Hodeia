pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Opens when an agent proposes a note for the project's memory, or saved one
// because the user asked: save or reject each proposal (its wording may be
// changed first), keep or remove each saved note.
StyledDialog {
    id: reviewWindow
    width: 620
    height: Math.min(640, parent ? parent.height - 80 : 640)
    anchors.centerIn: parent
    title: qsTr("Project Memory — %1").arg(configManager.lastProject)
    standardButtons: Dialog.Close

    readonly property int pending: projectMemoryController.proposals.length
                                   + projectMemoryController.savedNotes.length

    function report(error) {
        errorLabel.text = error;
    }

    onOpened: errorLabel.text = ""
    // Notes left to review, saved or proposed while HodeIA was closed.
    Component.onCompleted: if (pending > 0) Qt.callLater(open)
    // All reviewed: nothing left to show.
    onPendingChanged: if (pending === 0 && opened) close()

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                width: parent.width
                spacing: 12

                // ── Saved because the user asked ──
                Label {
                    Layout.fillWidth: true
                    visible: projectMemoryController.savedNotes.length > 0
                    wrapMode: Text.WordWrap
                    font.bold: true
                    color: Colors.text
                    text: qsTr("Saved in the memory at your request")
                }
                Repeater {
                    model: projectMemoryController.savedNotes
                    delegate: Rectangle {
                        id: savedNote
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: savedRow.implicitHeight + 16
                        radius: Style.radiusSmall
                        color: Colors.mantle
                        border.color: Colors.surface1
                        RowLayout {
                            id: savedRow
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 8
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Label {
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    color: Colors.text
                                    text: savedNote.modelData.text
                                }
                                Label {
                                    Layout.fillWidth: true
                                    color: Colors.overlay1
                                    font.pixelSize: Style.fontSmall
                                    text: [savedNote.modelData.author, savedNote.modelData.date]
                                          .filter(s => s !== "").join(" · ")
                                }
                            }
                            StyledButton {
                                text: qsTr("Keep")
                                highlighted: true
                                onClicked: reviewWindow.report(projectMemoryController.keep(savedNote.modelData.text))
                            }
                            StyledButton {
                                text: qsTr("Remove")
                                destructive: true
                                onClicked: reviewWindow.report(projectMemoryController.forget(savedNote.modelData.text))
                            }
                        }
                    }
                }

                // ── Proposed by agents ──
                Label {
                    Layout.fillWidth: true
                    visible: projectMemoryController.proposals.length > 0
                    wrapMode: Text.WordWrap
                    font.bold: true
                    color: Colors.text
                    text: qsTr("Proposed by agents: save them in the memory?")
                }
                Repeater {
                    model: projectMemoryController.proposals
                    delegate: Rectangle {
                        id: proposal
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: proposalColumn.implicitHeight + 16
                        radius: Style.radiusSmall
                        color: Colors.mantle
                        border.color: Colors.surface1
                        ColumnLayout {
                            id: proposalColumn
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 6
                            // The wording may be changed before saving.
                            TextArea {
                                id: wording
                                Layout.fillWidth: true
                                text: proposal.modelData.text
                                wrapMode: TextEdit.Wrap
                                font.family: Fonts.text
                                font.pixelSize: Style.fontReading
                                color: Colors.text
                                background: Rectangle {
                                    radius: Style.radiusSmall
                                    color: Colors.base
                                    border.width: 1
                                    border.color: wording.activeFocus ? Colors.primary : Colors.surface1
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                Label {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    color: Colors.overlay1
                                    font.pixelSize: Style.fontSmall
                                    text: [proposal.modelData.author, proposal.modelData.date]
                                          .filter(s => s !== "").join(" · ")
                                }
                                StyledButton {
                                    text: qsTr("Save")
                                    highlighted: true
                                    enabled: wording.text.trim() !== ""
                                    onClicked: reviewWindow.report(projectMemoryController.accept(proposal.modelData.text, wording.text))
                                }
                                StyledButton {
                                    text: qsTr("Reject")
                                    destructive: true
                                    onClicked: reviewWindow.report(projectMemoryController.reject(proposal.modelData.text))
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            id: errorLabel
            Layout.fillWidth: true
            visible: text !== ""
            color: Colors.red
            wrapMode: Text.WordWrap
        }
    }
}
