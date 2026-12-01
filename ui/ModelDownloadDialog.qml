// The default model (Qwen): offered when there is no local model, downloaded
// on request, with its progress.  See ModelDownloader.
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Item {
    id: control

    // Height taken by another window in the same corner (the app's update).
    property real bottomOffset: 0
    readonly property string sizeText: qsTr("%1 MB").arg(Math.round(modelDownloader.totalBytes / 1e6))
    signal configureBackend

    // At startup: only without any local model (see helpers.needsLocalModel()).
    function offerIfNeeded() {
        if (!modelDownloader.downloading && helpers.needsLocalModel())
            show(true);
    }

    // Asked by the user (Models menu).
    function request() {
        if (modelDownloader.downloading)
            progressDialog.open();
        else
            show(false);
    }

    function show(automatic) {
        offerDialog.automatic = automatic;
        offerDialog.resuming = modelDownloader.resumable;
        offerDialog.open();
    }

    StyledDialog {
        id: offerDialog
        property bool automatic: false
        property bool resuming: false

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: 540
        title: offerDialog.resuming ? qsTr("Resume the Model Download") : qsTr("Download the Default Model")

        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            Label {
                Layout.fillWidth: true
                visible: offerDialog.automatic
                text: qsTr("No local model is installed.")
                font.weight: Font.Bold
                wrapMode: Text.WordWrap
            }
            Label {
                Layout.fillWidth: true
                text: offerDialog.resuming ? qsTr("The download of %1 was interrupted. HodeIA can resume it where it stopped.").arg(modelDownloader.name) : qsTr("HodeIA can download %1, a small model that summarizes and answers questions on your computer, page images included (%2).").arg(modelDownloader.name).arg(control.sizeText)
                wrapMode: Text.WordWrap
            }
            StyledProgressBar {
                Layout.fillWidth: true
                visible: offerDialog.resuming
                value: modelDownloader.progress
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("You can also use another backend, or add your own GGUF model from the Models menu.")
                color: Colors.overlay1
                wrapMode: Text.WordWrap
            }
        }

        footer: DialogButtonBox {
            alignment: Qt.AlignRight
            spacing: 8
            padding: 16
            topPadding: 4
            background: Item {}
            StyledButton {
                text: qsTr("Configure a Backend...")
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    offerDialog.close();
                    control.configureBackend();
                }
            }
            StyledButton {
                text: qsTr("Later")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                // Not offered at startup any more; the menu stays.
                onClicked: {
                    if (offerDialog.automatic)
                        configManager.modelPromptDismissed = true;
                }
            }
            StyledButton {
                text: offerDialog.resuming ? qsTr("Resume") : qsTr("Download")
                emphasized: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: {
            // Started: if the app is closed meanwhile, offer to resume.
            configManager.modelPromptDismissed = false;
            // Open first: download() may fail (and close it) at once.
            progressDialog.open();
            modelDownloader.download();
        }
    }

    // Not modal: the app stays usable.
    StyledDialog {
        id: progressDialog
        parent: Overlay.overlay
        x: parent ? parent.width - width - 16 : 0
        y: parent ? parent.height - height - 16 - control.bottomOffset : 0
        width: 420
        modal: false
        closePolicy: Popup.NoAutoClose
        title: qsTr("Downloading the Model")

        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: modelDownloader.name
                elide: Text.ElideMiddle
            }
            StyledProgressBar {
                Layout.fillWidth: true
                value: modelDownloader.progress
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("%1% of %2 — you can keep working.").arg(Math.floor(modelDownloader.progress * 100)).arg(control.sizeText)
                wrapMode: Text.WordWrap
            }
        }

        footer: DialogButtonBox {
            alignment: Qt.AlignRight
            spacing: 8
            padding: 16
            topPadding: 4
            background: Item {}
            StyledButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                // As "Later": not offered at startup any more; the menu stays.
                onClicked: {
                    modelDownloader.cancel();
                    configManager.modelPromptDismissed = true;
                }
            }
            // Keeps what was received, resumed from the Models menu.
            StyledButton {
                text: qsTr("Pause")
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                onClicked: modelDownloader.pause()
            }
        }
    }

    Connections {
        target: modelDownloader
        function onInstalled(name) {
            progressDialog.close();
        }
        function onFailed(error) {
            progressDialog.close();
        }
    }
}
