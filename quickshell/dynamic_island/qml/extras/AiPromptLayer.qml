pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Quickshell
import Quickshell.Io


Item {
    id: aiPromptLayer

    signal closeRequested()

    property string initialPrompt: ""

    onVisibleChanged: {
        if (visible) {
            focusTimer.restart();
        }
    }

    function consumeInitialPrompt() {
        const p = initialPrompt.trim();
        if (p.length > 0) {
            initialPrompt = "";
            sendPrompt(p);
        }
    }

    Timer {
        id: focusTimer
        interval: 300
        repeat: false
        onTriggered: {
            aiInput.forceActiveFocus();
        }
    }

    function forceInputFocus() {
        focusTimer.restart();
    }

    property string welcomeMessage: ""

    Component.onCompleted: {
        var messages = [
            "READY TO BUILD? 🚀",
            "WHAT'S ON YOUR MIND? 💭",
            "LET'S CREATE SOMETHING. ✨",
            "HOW CAN I HELP? 🤖",
            "WHAT ARE WE CODING TODAY? 💻",
            "UNLEASH YOUR IDEAS. 💡"
        ];
        welcomeMessage = messages[Math.floor(Math.random() * messages.length)];
        loadSavedChats();
    }

    property string ollamaEndpoint: "opencode"
    property string ollamaModel: "opencode/deepseek-v4.1-flash-free"
    property string ollamaApiKey: ""
    property string textFontFamily: ""
    property color backgroundColor: "transparent"
    property color textColor: "#e6eaf2"
    property color accentColor: "#ffffff"
    
    property var chatHistory: []
    property string opencodeSessionId: ""
    property string opencodeResponseText: ""
    property string opencodeErrorText: ""
    property int opencodeThinkingIndex: -1

    // Persistent chat history
    readonly property string stateDir: Quickshell.env("HOME") + "/.local/state/quickshell"
    readonly property string historyFilePath: stateDir + "/ai-chat-history.json"
    readonly property int maxSavedChats: 50
    property var savedChats: []
    property string activeChatId: ""
    property bool historyPanelOpen: false
    property bool historyLoaded: false

    ListModel {
        id: savedChatsModel
    }

    Process {
        id: historyLoadProc
        stdout: StdioCollector {
            id: historyLoadStdout
        }
        onExited: (exitCode) => {
            aiPromptLayer.historyLoaded = true;
            if (exitCode !== 0) return;
            try {
                const parsed = JSON.parse(historyLoadStdout.text || "[]");
                if (Array.isArray(parsed)) {
                    const loaded = parsed.filter(c => c && c.id && Array.isArray(c.messages));
                    // Merge with any chat already started before load finished
                    if (aiPromptLayer.activeChatId !== "" && aiPromptLayer.chatHistory.length > 0) {
                        const filtered = loaded.filter(c => c.id !== aiPromptLayer.activeChatId);
                        aiPromptLayer.savedChats = filtered;
                        aiPromptLayer.persistCurrentChat();
                    } else {
                        aiPromptLayer.savedChats = loaded;
                        aiPromptLayer.rebuildSavedChatsModel();
                        if (loaded.length > 0 && aiPromptLayer.initialPrompt.trim().length === 0) {
                            aiPromptLayer.openSavedChat(loaded[0].id);
                        }
                    }
                }
            } catch (e) {
                aiPromptLayer.savedChats = [];
                aiPromptLayer.rebuildSavedChatsModel();
            }
        }
    }

    Process {
        id: historySaveProc
        onExited: (exitCode) => {
            if (exitCode !== 0) {
                console.warn("AiPromptLayer: failed to save chat history, exitCode =", exitCode);
            }
        }
    }

    function loadSavedChats() {
        historyLoadProc.command = ["sh", "-c", "cat \"$1\" 2>/dev/null || echo '[]'", "sh", historyFilePath];
        historyLoadProc.running = false;
        historyLoadProc.running = true;
    }

    function saveChatsToDisk() {
        const payload = JSON.stringify(savedChats);
        historySaveProc.command = [
            "sh", "-c",
            "mkdir -p \"$1\" && printf '%s' \"$3\" > \"$2.tmp\" && mv -f \"$2.tmp\" \"$2\"",
            "sh", stateDir, historyFilePath, payload
        ];
        historySaveProc.running = false;
        historySaveProc.running = true;
    }

    function rebuildSavedChatsModel() {
        savedChatsModel.clear();
        for (let i = 0; i < savedChats.length; i++) {
            const c = savedChats[i];
            savedChatsModel.append({
                "chatId": String(c.id || ""),
                "title": String(c.title || "Untitled chat"),
                "msgCount": Array.isArray(c.messages) ? c.messages.length : 0,
                "updatedAt": Number(c.updatedAt || 0)
            });
        }
    }

    function makeChatTitle(messages) {
        for (let i = 0; i < messages.length; i++) {
            if (messages[i] && messages[i].role === "user" && messages[i].content) {
                const oneLine = String(messages[i].content).replace(/\s+/g, " ").trim();
                if (oneLine.length > 0) {
                    return oneLine.length > 48 ? oneLine.slice(0, 48) + "…" : oneLine;
                }
            }
        }
        return "New chat";
    }

    function activeChatTitle() {
        if (activeChatId === "") return "";
        for (let i = 0; i < savedChats.length; i++) {
            if (savedChats[i].id === activeChatId) {
                return String(savedChats[i].title || "");
            }
        }
        return makeChatTitle(chatHistory);
    }

    function persistCurrentChat() {
        if (chatHistory.length === 0) return;
        if (activeChatId === "") {
            activeChatId = "chat_" + Date.now() + "_" + Math.floor(Math.random() * 10000);
        }
        const entry = {
            "id": activeChatId,
            "title": makeChatTitle(chatHistory),
            "sessionId": opencodeSessionId || "",
            "updatedAt": Date.now(),
            "messages": chatHistory.slice()
        };
        const next = [entry];
        for (let i = 0; i < savedChats.length; i++) {
            if (savedChats[i] && savedChats[i].id !== activeChatId) {
                next.push(savedChats[i]);
            }
            if (next.length >= maxSavedChats) break;
        }
        savedChats = next;
        rebuildSavedChatsModel();
        saveChatsToDisk();
    }

    function startNewChat() {
        if (opencodeProcess.running) {
            opencodeProcess.running = false;
        }
        opencodeThinkingIndex = -1;
        opencodeResponseText = "";
        opencodeErrorText = "";
        opencodeSessionId = "";
        activeChatId = "";
        chatHistory = [];
        chatModel.clear();
        historyPanelOpen = false;
        focusTimer.restart();
    }

    function openSavedChat(chatId) {
        if (opencodeProcess.running) {
            opencodeProcess.running = false;
        }
        for (let i = 0; i < savedChats.length; i++) {
            const c = savedChats[i];
            if (c && c.id === chatId) {
                activeChatId = c.id;
                opencodeSessionId = String(c.sessionId || "");
                opencodeThinkingIndex = -1;
                opencodeResponseText = "";
                opencodeErrorText = "";
                const msgs = Array.isArray(c.messages) ? c.messages.slice() : [];
                chatHistory = msgs;
                chatModel.clear();
                for (let j = 0; j < msgs.length; j++) {
                    chatModel.append({
                        "role": String(msgs[j].role || "user"),
                        "content": String(msgs[j].content || "")
                    });
                }
                historyPanelOpen = false;
                Qt.callLater(function() {
                    chatView.positionViewAtEnd();
                    aiInput.forceActiveFocus();
                });
                return;
            }
        }
    }

    function deleteSavedChat(chatId) {
        const next = savedChats.filter(c => c && c.id !== chatId);
        savedChats = next;
        rebuildSavedChatsModel();
        saveChatsToDisk();
        if (activeChatId === chatId) {
            startNewChat();
            historyPanelOpen = true;
        }
    }

    function formatRelativeTime(ts) {
        if (!ts || ts <= 0) return "";
        const diffSec = Math.max(0, Math.floor((Date.now() - ts) / 1000));
        if (diffSec < 60) return "just now";
        const diffMin = Math.floor(diffSec / 60);
        if (diffMin < 60) return diffMin + "m ago";
        const diffHr = Math.floor(diffMin / 60);
        if (diffHr < 24) return diffHr + "h ago";
        const diffDay = Math.floor(diffHr / 24);
        return diffDay + "d ago";
    }

    Process {
        id: opencodeProcess
        running: false

        stdout: SplitParser {
            splitMarker: "\n"
            onRead: (line) => {
                const trimmed = line.trim();
                if (!trimmed) return;
                try {
                    const ev = JSON.parse(trimmed);
                    if (ev.sessionID && aiPromptLayer.opencodeSessionId === "") {
                        aiPromptLayer.opencodeSessionId = String(ev.sessionID);
                    }
                    if (ev.type === "text" && ev.part && typeof ev.part.text === "string") {
                        aiPromptLayer.opencodeResponseText += ev.part.text;
                        if (aiPromptLayer.opencodeThinkingIndex >= 0 && aiPromptLayer.opencodeThinkingIndex < chatModel.count) {
                            chatModel.setProperty(aiPromptLayer.opencodeThinkingIndex, "content", aiPromptLayer.opencodeResponseText);
                        }
                    } else if (ev.type === "error") {
                        const msg = (ev.error && (ev.error.message || ev.error.data && ev.error.data.message))
                            || (typeof ev.error === "string" ? ev.error : "")
                            || "opencode returned an error.";
                        aiPromptLayer.opencodeErrorText = String(msg);
                    }
                } catch (e) {
                    // Ignore non-JSON log lines
                }
            }
        }

        stderr: StdioCollector {
            id: opencodeStderr
        }

        onExited: (exitCode) => {
            const idx = aiPromptLayer.opencodeThinkingIndex;
            const reply = aiPromptLayer.opencodeResponseText.trim();
            if (reply.length > 0) {
                const updatedHistory = aiPromptLayer.chatHistory.slice();
                updatedHistory.push({ "role": "assistant", "content": aiPromptLayer.opencodeResponseText });
                aiPromptLayer.chatHistory = updatedHistory;
                if (idx >= 0 && idx < chatModel.count) {
                    chatModel.setProperty(idx, "content", aiPromptLayer.opencodeResponseText);
                }
                aiPromptLayer.persistCurrentChat();
            } else {
                const errText = (aiPromptLayer.opencodeErrorText || opencodeStderr.text || "").trim();
                if (idx >= 0 && idx < chatModel.count) {
                    chatModel.setProperty(
                        idx,
                        "content",
                        errText.length > 0
                            ? "Error: " + errText
                            : "Error: opencode exited with code " + exitCode
                    );
                }
            }
            aiPromptLayer.opencodeThinkingIndex = -1;
        }
    }

    anchors.fill: parent
    anchors.margins: 12

    Rectangle {
        anchors.fill: parent
        color: aiPromptLayer.backgroundColor
        radius: 20

        ListModel {
            id: chatModel
        }

        FontLoader {
            id: stylishFont
            source: "../../fonts/Pacifico.ttf"
        }

        // Top bar (History toggle + current title + New chat)
        Item {
            id: topBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.topMargin: 8
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            height: 30
            z: 2

            Rectangle {
                id: historyBtn
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                height: 26
                width: historyBtnLabel.implicitWidth + 18
                radius: 8
                color: aiPromptLayer.historyPanelOpen
                    ? Qt.rgba(aiPromptLayer.accentColor.r, aiPromptLayer.accentColor.g, aiPromptLayer.accentColor.b, 0.22)
                    : (historyBtnMouse.containsMouse ? Qt.rgba(255, 255, 255, 0.12) : Qt.rgba(255, 255, 255, 0.05))
                border.color: aiPromptLayer.historyPanelOpen
                    ? Qt.rgba(aiPromptLayer.accentColor.r, aiPromptLayer.accentColor.g, aiPromptLayer.accentColor.b, 0.4)
                    : Qt.rgba(255, 255, 255, 0.1)
                border.width: 1

                Text {
                    id: historyBtnLabel
                    anchors.centerIn: parent
                    text: aiPromptLayer.historyPanelOpen
                        ? "← Back"
                        : ("History" + (aiPromptLayer.savedChats.length > 0 ? " (" + aiPromptLayer.savedChats.length + ")" : ""))
                    color: aiPromptLayer.textColor
                    font.family: aiPromptLayer.textFontFamily
                    font.pixelSize: 12
                }

                MouseArea {
                    id: historyBtnMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        aiPromptLayer.historyPanelOpen = !aiPromptLayer.historyPanelOpen;
                    }
                }
            }

            Text {
                anchors.left: historyBtn.right
                anchors.right: newChatBtn.left
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: aiPromptLayer.historyPanelOpen
                    ? "Chat History"
                    : aiPromptLayer.activeChatTitle()
                color: Qt.rgba(aiPromptLayer.textColor.r, aiPromptLayer.textColor.g, aiPromptLayer.textColor.b, 0.65)
                font.family: aiPromptLayer.textFontFamily
                font.pixelSize: 12
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }

            Rectangle {
                id: newChatBtn
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 26
                width: newChatLabel.implicitWidth + 18
                radius: 8
                color: newChatMouse.containsMouse ? Qt.rgba(255, 255, 255, 0.12) : Qt.rgba(255, 255, 255, 0.05)
                border.color: Qt.rgba(255, 255, 255, 0.1)
                border.width: 1

                Text {
                    id: newChatLabel
                    anchors.centerIn: parent
                    text: "+ New"
                    color: aiPromptLayer.textColor
                    font.family: aiPromptLayer.textFontFamily
                    font.pixelSize: 12
                }

                MouseArea {
                    id: newChatMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: aiPromptLayer.startNewChat()
                }
            }
        }

        Text {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -6
            width: parent.width * 0.9
            text: aiPromptLayer.welcomeMessage
            font.family: stylishFont.name
            font.pixelSize: 42
            font.weight: Font.Normal
            color: "#ffffff"
            visible: chatModel.count === 0 && !aiPromptLayer.historyPanelOpen
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
        }

        // Chat History Overlay
        Item {
            id: historyOverlay
            anchors.top: topBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: inputContainer.top
            anchors.margins: 12
            anchors.topMargin: 8
            visible: aiPromptLayer.historyPanelOpen
            z: 2

            Text {
                anchors.centerIn: parent
                text: "No saved chats yet."
                color: Qt.rgba(aiPromptLayer.textColor.r, aiPromptLayer.textColor.g, aiPromptLayer.textColor.b, 0.5)
                font.family: aiPromptLayer.textFontFamily
                font.pixelSize: 14
                visible: savedChatsModel.count === 0
            }

            ListView {
                id: historyListView
                anchors.fill: parent
                clip: true
                spacing: 6
                model: savedChatsModel

                delegate: Rectangle {
                    id: historyRow
                    required property string chatId
                    required property string title
                    required property int msgCount
                    required property real updatedAt

                    readonly property bool isActive: historyRow.chatId === aiPromptLayer.activeChatId

                    width: ListView.view.width
                    height: 50
                    radius: 10
                    color: historyRow.isActive
                        ? Qt.rgba(aiPromptLayer.accentColor.r, aiPromptLayer.accentColor.g, aiPromptLayer.accentColor.b, 0.14)
                        : (rowMouse.containsMouse ? Qt.rgba(255, 255, 255, 0.08) : Qt.rgba(255, 255, 255, 0.03))
                    border.color: historyRow.isActive
                        ? Qt.rgba(aiPromptLayer.accentColor.r, aiPromptLayer.accentColor.g, aiPromptLayer.accentColor.b, 0.35)
                        : Qt.rgba(255, 255, 255, 0.08)
                    border.width: 1

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: aiPromptLayer.openSavedChat(historyRow.chatId)
                    }

                    Column {
                        anchors.left: parent.left
                        anchors.right: deleteBtn.left
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 12
                        anchors.rightMargin: 8
                        spacing: 2

                        Text {
                            width: parent.width
                            text: historyRow.title
                            color: aiPromptLayer.textColor
                            font.family: aiPromptLayer.textFontFamily
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: historyRow.msgCount + (historyRow.msgCount === 1 ? " msg" : " msgs")
                                + (historyRow.updatedAt > 0 ? " · " + aiPromptLayer.formatRelativeTime(historyRow.updatedAt) : "")
                            color: Qt.rgba(aiPromptLayer.textColor.r, aiPromptLayer.textColor.g, aiPromptLayer.textColor.b, 0.5)
                            font.family: aiPromptLayer.textFontFamily
                            font.pixelSize: 11
                        }
                    }

                    Rectangle {
                        id: deleteBtn
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        height: 26
                        radius: 6
                        color: deleteMouse.containsMouse ? Qt.rgba(255, 90, 90, 0.25) : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "×"
                            color: deleteMouse.containsMouse
                                ? "#ff8a8a"
                                : Qt.rgba(aiPromptLayer.textColor.r, aiPromptLayer.textColor.g, aiPromptLayer.textColor.b, 0.55)
                            font.pixelSize: 16
                        }

                        MouseArea {
                            id: deleteMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: aiPromptLayer.deleteSavedChat(historyRow.chatId)
                        }
                    }
                }
            }
        }

        MouseArea {
            id: chatViewScrollInterceptor
            anchors.top: topBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: inputContainer.top
            anchors.margins: 16
            anchors.topMargin: 8
            visible: !aiPromptLayer.historyPanelOpen
            onWheel: (wheel) => { wheel.accepted = true; }

            ListView {
                id: chatView
                anchors.fill: parent
                clip: true
                model: chatModel
                spacing: 12
                
                delegate: Item {
                    id: chatDelegate
                    required property string role
                    required property string content

                    width: ListView.view.width
                    height: bubble.height + (chatDelegate.role === "assistant" ? 28 : 0)
                    
                    Rectangle {
                        id: bubble
                        
                        Text {
                            id: widthHelper
                            text: chatDelegate.content
                            font.family: aiPromptLayer.textFontFamily
                            font.pixelSize: 14
                            textFormat: Text.MarkdownText
                            visible: false
                        }
                        
                        width: Math.min(widthHelper.implicitWidth + 24, parent.width)
                        height: messageText.implicitHeight + 16
                        radius: 12
                        color: chatDelegate.role === "user" ? aiPromptLayer.accentColor : "transparent"
                        border.color: chatDelegate.role === "user" ? "transparent" : Qt.rgba(255, 255, 255, 0.1)
                        border.width: 1
                        anchors.right: chatDelegate.role === "user" ? parent.right : undefined
                        anchors.left: chatDelegate.role === "user" ? undefined : parent.left
                        
                        TextArea {
                            id: messageText
                            anchors.fill: parent
                            anchors.margins: 12
                            anchors.topMargin: 8
                            anchors.bottomMargin: 8
                            padding: 0
                            text: chatDelegate.content
                            color: chatDelegate.role === "user" ? "#10121a" : aiPromptLayer.textColor
                            font.family: aiPromptLayer.textFontFamily
                            font.pixelSize: 14
                            wrapMode: Text.WordWrap
                            textFormat: Text.MarkdownText
                            readOnly: true
                            selectByMouse: true
                            background: null
                        }
                    }
                    
                    Rectangle {
                        id: copyBtn
                        visible: chatDelegate.role === "assistant"
                        width: 50
                        height: 24
                        anchors.top: bubble.bottom
                        anchors.topMargin: 4
                        anchors.left: bubble.left
                        color: copyMouse.containsMouse ? Qt.rgba(255, 255, 255, 0.1) : "transparent"
                        radius: 6
                        
                        Text {
                            id: copyText
                            text: "Copy"
                            color: Qt.rgba(aiPromptLayer.textColor.r, aiPromptLayer.textColor.g, aiPromptLayer.textColor.b, 0.6)
                            font.family: aiPromptLayer.textFontFamily
                            font.pixelSize: 12
                            anchors.centerIn: parent
                        }
                        
                        MouseArea {
                            id: copyMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                messageText.selectAll();
                                messageText.copy();
                                messageText.deselect();
                                copyText.text = "Copied!";
                                copyFeedbackTimer.start();
                            }
                        }
                        
                        Timer {
                            id: copyFeedbackTimer
                            interval: 1500
                            onTriggered: copyText.text = "Copy"
                        }
                    }
                }
                
                onCountChanged: {
                    Qt.callLater(function() {
                        chatView.positionViewAtEnd();
                    });
                }
            }
        }

        // Input Area
        Rectangle {
            id: inputContainer
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 12
            height: 40
            radius: 12
            color: Qt.darker(aiPromptLayer.backgroundColor, 1.2)
            border.color: aiInput.activeFocus ? aiPromptLayer.accentColor : "transparent"
            border.width: 1

            TextInput {
                id: aiInput
                anchors.fill: parent
                anchors.margins: 10
                color: aiPromptLayer.textColor
                font.family: aiPromptLayer.textFontFamily
                font.pixelSize: 14
                clip: true
                verticalAlignment: TextInput.AlignVCenter
                Keys.onEscapePressed: {
                    if (aiPromptLayer.historyPanelOpen) {
                        aiPromptLayer.historyPanelOpen = false;
                    } else {
                        aiPromptLayer.closeRequested();
                    }
                }
                Keys.onReturnPressed: {
                    if (text.trim() !== "" && !opencodeProcess.running) {
                        aiPromptLayer.historyPanelOpen = false;
                        aiPromptLayer.sendPrompt(text.trim());
                        text = "";
                    }
                }
                
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.IBeamCursor
                    onClicked: {
                        console.log("AiPromptLayer: MouseArea clicked, forcing focus");
                        aiInput.forceActiveFocus();
                    }
                }
                
                onActiveFocusChanged: {
                    console.log("AiPromptLayer: aiInput activeFocus =", activeFocus);
                }
                
                
                Text {
                    text: "Ask AI..."
                    color: Qt.rgba(aiPromptLayer.textColor.r, aiPromptLayer.textColor.g, aiPromptLayer.textColor.b, 0.5)
                    visible: !aiInput.text && !aiInput.activeFocus
                    font: aiInput.font
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    function sendPrompt(prompt) {
        if (opencodeProcess.running) return;

        var userMsg = { "role": "user", "content": prompt };
        var newHistory = chatHistory.slice();
        newHistory.push(userMsg);
        chatHistory = newHistory;

        chatModel.append({ "role": "user", "content": prompt });
        chatModel.append({ "role": "assistant", "content": "Thinking..." });
        var thinkingIndex = chatModel.count - 1;
        persistCurrentChat();

        const endpoint = (ollamaEndpoint || "").trim();
        const useOpencode = endpoint === ""
            || endpoint === "opencode"
            || endpoint.indexOf("opencode:") === 0
            || endpoint.indexOf("ollama.com") !== -1;

        if (useOpencode) {
            dispatchOpencodeRequest(prompt, ollamaModel, thinkingIndex);
            return;
        }

        dispatchChatRequest(endpoint, ollamaModel, ollamaApiKey, thinkingIndex);
    }

    function dispatchOpencodeRequest(prompt, modelName, thinkingIndex) {
        const trimmedModel = (modelName || "").trim();
        const effectiveModel = trimmedModel.indexOf("/") !== -1
            ? trimmedModel
            : "opencode/deepseek-v4.1-flash-free";

        const args = [
            "sh", "-c",
            "bin=$(command -v opencode 2>/dev/null || echo \"$HOME/.opencode/bin/opencode\"); exec \"$bin\" run \"$@\" </dev/null",
            "opencode-wrapper",
            "--format", "json",
            "--archived",
            "--model", effectiveModel
        ];
        if (opencodeSessionId !== "") {
            args.push("--session", opencodeSessionId);
        }
        args.push(prompt);

        opencodeResponseText = "";
        opencodeErrorText = "";
        opencodeThinkingIndex = thinkingIndex;
        opencodeProcess.command = args;
        opencodeProcess.running = true;
    }

    function dispatchChatRequest(endpoint, modelName, apiKey, thinkingIndex) {
        const xhr = new XMLHttpRequest();
        xhr.open("POST", endpoint);
        xhr.setRequestHeader("Content-Type", "application/json");
        if (apiKey !== "") {
            xhr.setRequestHeader("Authorization", "Bearer " + apiKey);
        }

        const isOllamaGenerate = endpoint.indexOf("/api/generate") !== -1;
        const payload = isOllamaGenerate
            ? {
                "model": modelName,
                "prompt": chatHistory.length > 0 ? chatHistory[chatHistory.length - 1].content : "",
                "stream": false
            }
            : {
                "model": modelName,
                "messages": chatHistory,
                "stream": false
            };

        xhr.onreadystatechange = function() {
            if (xhr.readyState === XMLHttpRequest.DONE) {
                if (xhr.status === 200) {
                    try {
                        const response = JSON.parse(xhr.responseText);
                        let aiMsg = null;
                        if (response && response.message && response.message.content !== undefined) {
                            aiMsg = response.message;
                        } else if (response && response.choices && response.choices.length > 0 && response.choices[0].message) {
                            aiMsg = response.choices[0].message;
                        } else if (response && typeof response.response === "string") {
                            aiMsg = { "role": "assistant", "content": response.response };
                        }

                        if (!aiMsg || aiMsg.content === undefined) {
                            chatModel.setProperty(thinkingIndex, "content", "Error parsing response.");
                            return;
                        }

                        const updatedHistory = chatHistory.slice();
                        updatedHistory.push(aiMsg);
                        chatHistory = updatedHistory;

                        chatModel.setProperty(thinkingIndex, "content", String(aiMsg.content));
                        aiPromptLayer.persistCurrentChat();
                    } catch (e) {
                        chatModel.setProperty(thinkingIndex, "content", "Error parsing response.");
                    }
                } else if ((xhr.status === 401 || xhr.status === 402) && endpoint.indexOf("ollama.com") !== -1) {
                    const tagsXhr = new XMLHttpRequest();
                    tagsXhr.open("GET", "http://localhost:11434/api/tags");
                    tagsXhr.onreadystatechange = function() {
                        if (tagsXhr.readyState === XMLHttpRequest.DONE) {
                            if (tagsXhr.status === 200) {
                                try {
                                    const tagsData = JSON.parse(tagsXhr.responseText);
                                    const localModel = (tagsData.models && tagsData.models.length > 0)
                                        ? tagsData.models[0].name
                                        : modelName;
                                    dispatchChatRequest("http://localhost:11434/api/chat", localModel, "", thinkingIndex);
                                    return;
                                } catch (e) {}
                            }
                            chatModel.setProperty(thinkingIndex, "content", "ollama.com returned " + xhr.status + " (credits/auth required) and local Ollama is unavailable.");
                        }
                    };
                    tagsXhr.send();
                } else {
                    chatModel.setProperty(thinkingIndex, "content", "Error: " + xhr.status + " " + xhr.statusText);
                }
            }
        };

        xhr.send(JSON.stringify(payload));
    }
}
