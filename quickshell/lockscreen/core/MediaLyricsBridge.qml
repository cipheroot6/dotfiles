import QtQml
import QtQuick
import IslandBackend
import Quickshell.Services.Mpris

Item {
    id: root

    visible: false

    property bool expandedProgressActive: false
    property string lastActivePlayerDbusName: ""
    property var playersList: Mpris.players.values !== undefined ? Mpris.players.values : Mpris.players
    property var activePlayer: null
    property bool userSelectedPlayer: false
    property string manuallySelectedPlayerDbusName: ""

    readonly property string activePlayerName: {
        if (!activePlayer)
            return "";
        if (activePlayer.identity)
            return activePlayer.identity;
        if (activePlayer.dbusName) {
            const parts = activePlayer.dbusName.split('.');
            const last = parts[parts.length - 1];
            if (last.startsWith("MediaPlayer2."))
                return last.replace("MediaPlayer2.", "");
            return last;
        }
        return "Player";
    }
    readonly property string lyricsLookupTitle: activePlayer ? (activePlayer.trackTitle || activePlayer.title || "") : ""
    readonly property string lyricsLookupArtist: {
        if (!activePlayer)
            return "";
        let a = activePlayer.artist;
        if (!a && activePlayer.metadata)
            a = activePlayer.metadata["xesam:artist"];
        if (a) {
            if (typeof a !== "string" && typeof a.length === "number") {
                const items = [];
                for (let i = 0; i < a.length; i++)
                    items.push(String(a[i]));
                return items.join(", ");
            }
            return String(a);
        }
        return "";
    }
    readonly property string currentTrack: activePlayer ? (lyricsLookupTitle !== "" ? lyricsLookupTitle : "Unknown") : ""
    readonly property string currentArtist: {
        if (!activePlayer)
            return "";
        if (lyricsLookupArtist !== "")
            return lyricsLookupArtist;
        return "Unknown";
    }
    readonly property string currentArtUrl: activePlayer ? (activePlayer.trackArtUrl || activePlayer.artUrl || "") : ""
    readonly property string inlineLyricsRaw: {
        if (!activePlayer || !activePlayer.metadata)
            return "";
        let inlineLyrics = activePlayer.metadata["xesam:asText"];
        if (!inlineLyrics)
            inlineLyrics = activePlayer.metadata["xesam:comment"];
        if (inlineLyrics && typeof inlineLyrics !== "string" && typeof inlineLyrics.length === "number") {
            const lines = [];
            for (let i = 0; i < inlineLyrics.length; i++)
                lines.push(String(inlineLyrics[i]));
            return lines.join("\n");
        }
        return inlineLyrics ? String(inlineLyrics) : "";
    }

    property real trackProgress: 0
    property string timePlayed: "0:00"
    property string timeTotal: "0:00"
    property string ytCaption: ""
    property bool ytFetchingCaptions: false
    property string _ytLastLookupKey: ""

    readonly property string currentLyric: SysBackend && SysBackend.lyricsCurrentLyric !== undefined ? SysBackend.lyricsCurrentLyric : ""
    readonly property bool isSynced: SysBackend && SysBackend.lyricsIsSynced !== undefined ? SysBackend.lyricsIsSynced : false
    readonly property string backendStatus: SysBackend && SysBackend.lyricsBackendStatus !== undefined ? SysBackend.lyricsBackendStatus : "idle"
    readonly property var plainLines: parsePlainLyrics(inlineLyricsRaw)
    readonly property string plainLyric: plainLines.length > 0 ? plainLines[0] : ""
    readonly property string trackUrl: activePlayer && activePlayer.metadata && activePlayer.metadata["xesam:url"] ? activePlayer.metadata["xesam:url"] : ""
    readonly property bool isYtUrl: trackUrl.indexOf("youtube.com") > -1 || trackUrl.indexOf("youtu.be") > -1
    readonly property bool hasPrimaryLyrics: isSynced || plainLyric !== "" || currentLyric !== "" || inlineLyricsRaw !== ""
    readonly property string displayText: {
        if (currentTrack === "")
            return "";
        if (isSynced && currentLyric !== "")
            return currentLyric;
        if (plainLyric !== "")
            return plainLyric;
        if ((isYtUrl || backendStatus === "missing" || backendStatus === "error") && ytCaption !== "")
            return ytCaption;
        return "";
    }

    signal trackChanged()
    signal lyricsStateChanged()
    signal activePlaybackStateChanged(bool playing)

    function formatTime(val) {
        const num = Number(val);
        if (isNaN(num) || num <= 0)
            return "0:00";

        let totalSeconds = 0;
        if (num < 10000)
            totalSeconds = Math.floor(num);
        else if (num < 1e+08)
            totalSeconds = Math.floor(num / 1000);
        else
            totalSeconds = Math.floor(num / 1e+06);
        const m = Math.floor(totalSeconds / 60);
        const s = Math.floor(totalSeconds % 60);
        return m + ":" + (s < 10 ? "0" : "") + s;
    }

    function cleanLyricLineText(text) {
        return String(text === undefined || text === null ? "" : text).replace(/\s+/g, " ").trim();
    }

    function parsePlainLyrics(rawLyrics) {
        const source = String(rawLyrics === undefined || rawLyrics === null ? "" : rawLyrics);
        const rows = source.split(/\r?\n/);
        const parsed = [];
        for (let i = 0; i < rows.length; i++) {
            const row = rows[i].trim();
            if (row === "" || /^\[[a-zA-Z]+:.*\]$/.test(row))
                continue;
            const lineText = cleanLyricLineText(row.replace(/\[(\d{1,2}):(\d{2})(?:\.(\d{1,3}))?\]/g, ""));
            if (lineText !== "")
                parsed.push(lineText);
        }
        return parsed;
    }

    function playerHasTrackInfo(player) {
        if (!player)
            return false;
        if ((player.trackTitle || player.title || "") !== "")
            return true;
        if (!player.metadata)
            return false;
        return Boolean(player.metadata["xesam:title"] || player.metadata["mpris:trackid"] || player.metadata["xesam:url"]);
    }

    function findPlayerByDbusName(dbusName) {
        if (!playersList || !dbusName)
            return null;
        for (let i = 0; i < playersList.length; i++) {
            if (playersList[i].dbusName === dbusName)
                return playersList[i];
        }
        return null;
    }

    function resolveActivePlayer() {
        if (!playersList || playersList.length === 0)
            return null;

        if (userSelectedPlayer && manuallySelectedPlayerDbusName !== "") {
            const manual = findPlayerByDbusName(manuallySelectedPlayerDbusName);
            if (manual)
                return manual;
            userSelectedPlayer = false;
        }

        for (let i = 0; i < playersList.length; i++) {
            if (playersList[i].playbackState === MprisPlaybackState.Playing)
                return playersList[i];
        }

        const rememberedPlayer = findPlayerByDbusName(lastActivePlayerDbusName);
        if (rememberedPlayer && (playerHasTrackInfo(rememberedPlayer) || rememberedPlayer.canControl))
            return rememberedPlayer;

        for (let i = 0; i < playersList.length; i++) {
            if (playersList[i].playbackState === MprisPlaybackState.Paused && playerHasTrackInfo(playersList[i]))
                return playersList[i];
        }
        for (let i = 0; i < playersList.length; i++) {
            if (playersList[i].canControl)
                return playersList[i];
        }
        return playersList[0];
    }

    function cycleActivePlayer() {
        if (!playersList || playersList.length <= 1)
            return;

        let currentIndex = -1;
        if (activePlayer) {
            for (let i = 0; i < playersList.length; i++) {
                if (playersList[i].dbusName === activePlayer.dbusName) {
                    currentIndex = i;
                    break;
                }
            }
        }
        const next = playersList[(currentIndex + 1) % playersList.length];
        if (next) {
            userSelectedPlayer = true;
            manuallySelectedPlayerDbusName = next.dbusName;
            refreshActivePlayer();
        }
    }

    function refreshActivePlayer() {
        const next = resolveActivePlayer();
        if (next !== activePlayer) {
            lastActivePlayerDbusName = (next && next.dbusName) ? next.dbusName : "";
            activePlayer = next;
        }
    }

    function ytPositionMs() {
        if (!activePlayer)
            return 0;
        const pos = Number(activePlayer.position) || 0;
        if (pos > 1e6)
            return Math.floor(pos / 1000);
        if (pos < 10000)
            return Math.floor(pos * 1000);
        return Math.floor(pos);
    }

    function ensureYtCaptionLookup() {
        const lookupKey = lyricsLookupTitle + "|" + lyricsLookupArtist;
        if (_ytLastLookupKey !== lookupKey) {
            _ytLastLookupKey = lookupKey;
            ytCaption = "";
            ytFetchingCaptions = true;
            pollYtCaptions();
        }
    }

    function pollYtCaptions() {
        if (!isYtUrl && backendStatus !== "missing" && backendStatus !== "error")
            return;

        const track = lyricsLookupTitle;
        const artist = lyricsLookupArtist;
        if (!isYtUrl && (!track || track === "Unknown")) {
            ytCaption = "";
            ytFetchingCaptions = false;
            return;
        }

        const url = "http://127.0.0.1:8765/ytcaptions"
            + "?track_name=" + encodeURIComponent(track)
            + "&artist_name=" + encodeURIComponent(artist)
            + "&position_ms=" + ytPositionMs()
            + (trackUrl !== "" ? "&url=" + encodeURIComponent(trackUrl) : "");

        const xhr = new XMLHttpRequest();
        xhr.onreadystatechange = function() {
            if (xhr.readyState !== 4)
                return;
            if (xhr.status === 202) {
                ytFetchingCaptions = true;
                return;
            }
            ytFetchingCaptions = false;
            if (xhr.status === 200) {
                try {
                    const data = JSON.parse(xhr.responseText);
                    ytCaption = data.text || "";
                } catch (e) {
                    ytCaption = "";
                }
            } else {
                ytCaption = "";
            }
            root.lyricsStateChanged();
        };
        xhr.open("GET", url, true);
        xhr.send();
    }

    onPlayersListChanged: refreshActivePlayer()
    onCurrentTrackChanged: {
        ytCaption = "";
        ytFetchingCaptions = false;
        _ytLastLookupKey = "";
        trackChanged();
    }

    Connections {
        target: SysBackend

        function onLyricsBackendStatusChanged() { root.lyricsStateChanged(); }
        function onLyricsIsSyncedChanged() { root.lyricsStateChanged(); }
        function onLyricsCurrentLyricChanged() { root.lyricsStateChanged(); }
    }

    Instantiator {
        model: root.playersList

        delegate: Connections {
            required property var modelData
            target: modelData

            function onPlaybackStateChanged() {
                root.refreshActivePlayer();
                if (target === root.activePlayer)
                    root.activePlaybackStateChanged(target.playbackState === MprisPlaybackState.Playing);
            }

            function onMetadataChanged() {
                root.refreshActivePlayer();
            }
        }
    }

    Timer {
        id: progressPoller
        interval: 500
        running: root.activePlayer !== null && root.expandedProgressActive
        repeat: true
        onTriggered: {
            const player = root.activePlayer;
            if (!player)
                return;

            const currentPos = Number(player.position) || 0;
            let totalLen = Number(player.length) || 0;
            if (totalLen <= 0 && player.metadata && player.metadata["mpris:length"])
                totalLen = Number(player.metadata["mpris:length"]);

            if (totalLen > 0) {
                root.trackProgress = currentPos / totalLen;
                root.timePlayed = root.formatTime(currentPos);
                root.timeTotal = root.formatTime(totalLen);
            } else {
                root.trackProgress = 0;
                root.timePlayed = root.formatTime(currentPos);
                root.timeTotal = "0:00";
            }
        }
    }

    Timer {
        id: ytCaptionPoller
        interval: root.ytFetchingCaptions ? 3000 : 1500
        repeat: true
        running: {
            if (!root.activePlayer)
                return false;
            if (root.activePlayer.playbackState !== MprisPlaybackState.Playing)
                return false;
            if (!root.currentTrack || root.currentTrack === "Unknown")
                return false;
            if (root.hasPrimaryLyrics)
                return false;
            if (!root.isYtUrl && (root.backendStatus === "starting" || root.backendStatus === "idle"))
                return false;
            return true;
        }
        onTriggered: root.pollYtCaptions()
    }
}
