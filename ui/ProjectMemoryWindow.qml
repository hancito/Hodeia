pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The project's memory (memory.md): the notes served to the agents, and the
// notes agents proposed, which wait for the user's validation.
StyledDialog {
    id: memoryWindow
    width: 680
    height: 720
    anchors.centerIn: parent
    title: qsTr("Project Memory — %1").arg(configManager.lastProject)
    standardButtons: Dialog.Close

    // The editor holds the user's changes until saved: an update of the
    // file (an agent's proposal) does not overwrite them.
    property bool edited: false

    /// The user wants to review the agents' notes (MemoryReviewWindow).
    signal requestReview

    function loadEditor() {
        editor.text = projectMemoryController.memory;
        edited = false;
    }
    function report(error) {
        errorLabel.text = error;
    }

    onOpened: {
        errorLabel.text = "";
        projectMemoryController.reload();
        loadEditor();
    }

    Connections {
        target: projectMemoryController
        function onChanged() {
            if (!memoryWindow.edited)
                memoryWindow.loadEditor();
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Colors.overlay2
            text: qsTr("Notes on this project (its subject, decisions, your preferences) given to the agents at the start of each session. Agents only propose notes: they are used once you accept them.")
        }

        // ── Notes agents proposed or saved: reviewed in their own window ──
        Rectangle {
            Layout.fillWidth: true
            visible: review.count > 0
            implicitHeight: reviewRow.implicitHeight + 16
            radius: Style.radiusSmall
            color: Colors.mantle
            border.color: Colors.primary
            RowLayout {
                id: reviewRow
                anchors.fill: parent
                anchors.margins: 8
                Label {
                    id: review
                    readonly property int count: projectMemoryController.proposals.length
                                                 + projectMemoryController.savedNotes.length
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Colors.text
                    text: qsTr("%n note(s) from agents to review.", "", count)
                }
                StyledButton {
                    text: qsTr("Review")
                    highlighted: true
                    onClicked: memoryWindow.requestReview()
                }
            }
        }

        // ── Memory ──
        StyledGroupBox {
            Layout.fillWidth: true
            Layout.fillHeight: true
            title: qsTr("Memory (Markdown)")

            ScrollView {
                anchors.fill: parent
                TextArea {
                    id: editor
                    wrapMode: TextEdit.Wrap
                    font.family: Fonts.text
                    font.pixelSize: Style.fontReading
                    color: Colors.text
                    placeholderText: qsTr("No note yet. For example:\n- This project prepares a statistics course for second-year economics students.\n- Prefer French sources, with worked examples.")
                    placeholderTextColor: Colors.overlay1
                    background: Rectangle {
                        radius: Style.radiusSmall
                        color: Colors.base
                        border.width: 1
                        border.color: editor.activeFocus ? Colors.primary : Colors.surface1
                    }
                    onTextChanged: if (activeFocus) memoryWindow.edited = true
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

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                color: Colors.overlay1
                font.pixelSize: Style.fontSmall
                text: projectMemoryController.filePath
            }
            StyledButton {
                text: qsTr("Open in Editor")
                onClicked: memoryWindow.report(projectMemoryController.openInEditor())
            }
            StyledButton {
                text: qsTr("Undo Changes")
                enabled: memoryWindow.edited
                onClicked: memoryWindow.loadEditor()
            }
            StyledButton {
                text: qsTr("Save")
                highlighted: true
                enabled: memoryWindow.edited
                onClicked: {
                    const error = projectMemoryController.saveMemory(editor.text);
                    memoryWindow.report(error);
                    if (error === "")
                        memoryWindow.loadEditor();
                }
            }
        }
    }
}
