pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

Rectangle {
    id: queryPane
    property int activeQueryId: 0
    property string lastResponse: ""
    property bool querying: false
    // The question lastResponse answers, and whether it is an error.
    property string lastQuestion: ""
    property bool lastFailed: false

    // Bumped on every model change: the lookups below loop over rowCount(),
    // which QML can't track, so they depend on this to re-evaluate (e.g.
    // after the active query was deleted).
    property int modelRevision: 0

    // History emptied (everything deleted, empty project): nothing left to
    // show, the question field included.  The source model, not the proxy:
    // a search filter matching nothing must not clear anything.
    function clearIfHistoryEmpty() {
        if (databaseManager.queryModel.rowCount() === 0 && !querying) {
            lastResponse = "";
            queryLlm.text = "";
        }
    }

    function activeQueryExists() {
        for (var i = 0; i < databaseManager.queryProxyModel.rowCount(); i++)
            if (databaseManager.queryProxyModel.get(i, "id") === activeQueryId)
                return true;
        return false;
    }

    Connections {
        target: databaseManager.queryProxyModel
        function onRowsInserted() {
            queryPane.modelRevision++;
        }
        function onRowsRemoved() {
            queryPane.modelRevision++;
            // The shown answer belonged to a deleted query: drop it too.
            if (queryPane.activeQueryId !== 0 && !queryPane.activeQueryExists())
                queryPane.lastResponse = "";
            queryPane.clearIfHistoryEmpty();
        }
        function onModelReset() {
            queryPane.modelRevision++;
            if (!queryPane.activeQueryExists())
                queryPane.lastResponse = "";
            queryPane.clearIfHistoryEmpty();
        }
        function onDataChanged() {
            queryPane.modelRevision++;
        }
    }

    // Typing in the question field breaks its binding: put the active query
    // back whenever it changes (another query selected, the active one
    // deleted, everything deleted).
    onActiveQueryTextChanged: queryLlm.text = activeQueryText

    // Live lookup of the active query from the proxy model.
    readonly property string activeQueryText: {
        modelRevision;
        if (activeQueryId === 0)
            return "";
        for (var i = 0; i < databaseManager.queryProxyModel.rowCount(); i++) {
            var rowId = databaseManager.queryProxyModel.get(i, "id");
            if (rowId === activeQueryId)
                return databaseManager.queryProxyModel.get(i, "queryText");
        }
        return "";
    }
    readonly property string activeQueryResponse: {
        modelRevision;
        if (activeQueryId === 0)
            return "";
        for (var i = 0; i < databaseManager.queryProxyModel.rowCount(); i++) {
            var rowId = databaseManager.queryProxyModel.get(i, "id");
            if (rowId === activeQueryId)
                return databaseManager.queryProxyModel.get(i, "response");
        }
        return "";
    }

    // Context budget for the active backend; re-evaluated when the setting,
    // the backend or the model changes.
    readonly property var contextInfo: {
        configManager.activeBackend;
        configManager.activeModel;
        return queryController.contextInfo(contextSpinner.value);
    }

    // The answer shown (see textEditor), when there is one to export.
    readonly property bool canExport: activeQueryResponse !== "" || (lastResponse !== "" && !lastFailed)

    function exportPdf() {
        let question = lastQuestion;
        let answer = lastResponse;
        let subtitle = "";
        if (activeQueryResponse !== "") {
            question = activeQueryText;
            answer = activeQueryResponse;
            const proxy = databaseManager.queryProxyModel;
            for (let i = 0; i < proxy.rowCount(); i++) {
                if (proxy.get(i, "id") === activeQueryId) {
                    subtitle = [proxy.get(i, "model"), proxy.get(i, "formattedDate")].filter(s => s).join(" · ");
                    break;
                }
            }
        }
        pdfSaveDialog.docTitle = question;
        pdfSaveDialog.docSubtitle = subtitle;
        pdfSaveDialog.docMessages = [{ role: "user", text: question }, { role: "assistant", text: answer }];
        pdfSaveDialog.open();
    }

    // 16384 → "16k", 20000 → "19.5k"
    function formatTokens(v) {
        if (v < 1024)
            return String(v);
        const k = v / 1024;
        return (Number.isInteger(k) ? k : k.toFixed(1)) + "k";
    }

    border.width: 1
    border.color: Colors.surface1
    radius: Style.radiusLarge
    color: Colors.surface0

    Connections {
        target: queryController
        function onQueryStarted() {
            queryPane.querying = true;
            queryPane.lastQuestion = queryLlm.text;
        }
        function onQueryFinished(response, success, error) {
            queryPane.querying = false;
            queryPane.lastFailed = !success;
            if (success) {
                queryPane.lastResponse = response;
            } else {
                queryPane.lastResponse = qsTr("Error: %1").arg(error);
            }
        }
        function onQueryStopped() {
            queryPane.querying = false;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Style.paneMargin
        spacing: Style.spacing
        RowLayout {
            Layout.fillWidth: true
            StyledTextField {
                id: queryLlm
                Layout.fillWidth: true
                placeholderText: qsTr("Query your library")
                text: queryPane.activeQueryText
                enabled: !queryPane.querying
                onAccepted: queryController.startQuery(queryLlm.text, contextSpinner.value)
            }

            StyledBusyIndicator {
                running: queryPane.querying
                visible: queryPane.querying
            }

            StyledButton {
                text: queryPane.querying ? qsTr("Stop") : qsTr("Query")
                toolTip: queryPane.querying ? "" : qsTr("Query")
                icon.width: 24
                icon.height: 24
                icon.source: queryPane.querying ? "qrc:/Resources/circle-xmark.svg" : "qrc:/Resources/ai-svgrepo-com.svg"
                highlighted: true
                destructive: queryPane.querying
                onClicked: queryPane.querying ? queryController.stopQuery() : queryController.startQuery(queryLlm.text, contextSpinner.value)
            }
        }

        ColumnLayout {
            spacing: 5
            Layout.fillWidth: true
            Layout.fillHeight: true
            ScrollView {
                id: answerScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                ScrollBar.vertical: StyledScrollBar {
                    parent: answerScroll
                    x: answerScroll.width - width
                    y: answerScroll.topPadding
                    height: answerScroll.availableHeight
                }
                TextArea {
                    id: textEditor
                    readOnly: true
                    font.family: Fonts.text
                    font.pixelSize: Style.fontReading
                    // Markdown converted to spaced-out HTML (MarkdownText has
                    // no paragraph spacing); unhinted, see the summary tab.
                    textFormat: TextEdit.RichText
                    font.hintingPreference: Font.PreferNoHinting
                    wrapMode: TextEdit.WordWrap
                    // Prefer the active query response; fall back to lastResponse from a live query.
                    text: helpers.markdownToHtml(queryPane.activeQueryResponse !== "" ? queryPane.activeQueryResponse : queryPane.lastResponse !== "" ? queryPane.lastResponse : qsTr("Ask a question about your paper library..."))
                }
            }

            RowLayout {
                id: buttonRowquery
                spacing: 10
                Layout.fillWidth: true
                Label {
                    text: qsTr("Context")
                }
                // Prompt budget in tokens (0 = auto).  Type e.g. "24k",
                // "20000" or "auto".
                StyledSpinBox {
                    id: contextSpinner
                    Layout.preferredWidth: 170
                    from: 0
                    to: queryPane.contextInfo.maxTokens
                    stepSize: 2048
                    editable: true
                    value: configManager.queryContextTokens
                    onValueModified: configManager.queryContextTokens = value
                    validator: RegularExpressionValidator {
                        regularExpression: /^\s*(auto.*|\d+(\.\d+)?\s*k?)\s*$/i
                    }
                    textFromValue: function (v) {
                        return v === 0 ? qsTr("Auto (%1)").arg(queryPane.formatTokens(queryPane.contextInfo.autoTokens)) : queryPane.formatTokens(v);
                    }
                    valueFromText: function (text) {
                        const t = text.trim().toLowerCase();
                        if (t.startsWith("auto"))
                            return 0;
                        const n = parseFloat(t);
                        if (isNaN(n))
                            return value;
                        return Math.round(t.endsWith("k") ? n * 1024 : n);
                    }
                }
                // Where the local model will run with this budget.
                Label {
                    visible: !queryPane.contextInfo.remote && queryPane.contextInfo.placement !== ""
                    font.pixelSize: Style.fontSmall
                    font.bold: true
                    text: {
                        const p = queryPane.contextInfo.placement;
                        const where = p === "gpu" ? qsTr("GPU") : p === "split" ? qsTr("GPU + CPU") : qsTr("CPU (slow)");
                        return queryPane.contextInfo.truncated ? qsTr("%1 · truncated").arg(where) : where;
                    }
                    color: queryPane.contextInfo.truncated || queryPane.contextInfo.placement === "cpu" ? Colors.red : queryPane.contextInfo.placement === "split" ? Colors.primary : Colors.green
                }

                Item {
                    Layout.fillWidth: true
                }

                StyledButton {
                    text: qsTr("PDF")
                    toolTip: qsTr("Export the query and its answer as PDF")
                    icon.width: 24
                    icon.height: 24
                    icon.source: "qrc:/Resources/file-pdf-solid-full.svg"
                    enabled: queryPane.canExport && !queryPane.querying
                    onClicked: queryPane.exportPdf()
                }
            }
        }
    }

    FileDialog {
        id: pdfSaveDialog
        // Taken when the dialog opens: what is shown may change behind it.
        property string docTitle: ""
        property string docSubtitle: ""
        property var docMessages: []
        title: qsTr("Save Query as PDF")
        fileMode: FileDialog.SaveFile
        nameFilters: ["PDF Files (*.pdf)"]
        defaultSuffix: "pdf"
        onAccepted: {
            const result = helpers.exportConversationPdf(docTitle, docSubtitle, docMessages, selectedFile.toString());
            if (result)
                messageBox.showInfo(qsTr("PDF Saved"), qsTr("The query was saved to:\n%1").arg(result));
            else
                messageBox.showError(qsTr("PDF Export Failed"), qsTr("The query could not be saved. See the log for details."));
        }
    }

    MessageBox {
        id: messageBox
    }
}
