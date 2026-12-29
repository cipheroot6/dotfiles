import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts
import "../effects"

Item {
    id: vault

    // ── Public references & theme ───────────────────────────────────────────
    property var orbRef: null
    property real orbAnchorFromBottom: 66 // vertical center of orb above bottom of leftRail (px)
    property real topBarHeight: 32
    property real bottomRailHeight: 10
    property real leftRailWidth: 32
    readonly property real vortexH: 320
    readonly property real orbCenterY: vortexH - orbAnchorFromBottom

    property color cPillBg: "#c410121a"
    property color cPillBorder: "#33e6eaf2"
    property color cText: "#e6eaf2"
    property color cMuted: "#9ca3b8"
    property color cAccent: "#ffffff"
    property color cWarm: "#fab387"
    property color cCool: "#89dceb"
    property color cDanger: "#f38ba8"
    property color cSuccess: "#a6e3a1"
    property string barFont: "JetBrainsMono Nerd Font Propo"

    // Emitted so quickbar fires LiquidPlasmaGlow ripples from the singularity (#4)
    signal rippleRequested(string tone, real durationScale)

    // ── Public state ────────────────────────────────────────────────────────
    property var items: []
    property bool loaded: false
    property bool open: false
    property bool pinned: false
    property bool orbHovered: false
    property bool cardHovered: false
    property bool dragOverOrb: false
    property bool dragOverCard: false
    property bool draggingOut: false
    property bool draggingBundle: false
    property string draggingItemId: ""
    property string draggingItemLabel: ""
    property string toastItemId: ""
    property string statusHint: ""
    property real ejectAnimT: 0.0

    readonly property bool isInternalDrag: draggingItemId !== ""
    readonly property bool vaporizeHover: isInternalDrag && dragOverOrb
    readonly property bool isDragHovering: (dragOverOrb && !isInternalDrag) || dragOverCard
    readonly property bool swallowActive: swallowQueue.length > 0 || swallowCooldownTimer.running
    readonly property int itemCount: items.length
    readonly property bool popupVisible: open || vaultMetaball.isVisible
    readonly property bool overlayVisible: isDragHovering || vaporizeHover || swallowQueue.length > 0 || tetherAlpha > 0.01

    // Live cursor & tidal pull vector (#1, #5)
    property real dragCursorX: 90
    property real dragCursorY: orbCenterY
    property bool hasDragCursor: false
    readonly property real pullDirX: {
        if (!hasDragCursor || (!isDragHovering && !vaporizeHover)) return 0.0;
        const dx = dragCursorX - 16;
        const dy = dragCursorY - orbCenterY;
        const d = Math.max(1.0, Math.hypot(dx, dy));
        return Math.max(-1.0, Math.min(1.0, dx / d));
    }
    readonly property real pullDirY: {
        if (!hasDragCursor || (!isDragHovering && !vaporizeHover)) return 0.0;
        const dx = dragCursorX - 16;
        const dy = dragCursorY - orbCenterY;
        const d = Math.max(1.0, Math.hypot(dx, dy));
        return Math.max(-1.0, Math.min(1.0, dy / d));
    }

    // Color-sampled orbiting motes for shader (#3)
    readonly property var moteColors: {
        const out = [];
        const lim = Math.min(6, items.length);
        for (let i = 0; i < lim; i++) {
            const it = items[i];
            out.push((it && it.accentHex) ? Qt.color(it.accentHex) : defaultColorForItem(it));
        }
        return out;
    }

    readonly property string stateDir: Quickshell.env("HOME") + "/.local/state/quickshell"
    readonly property string storePath: stateDir + "/event-horizon-shelf.json"
    readonly property string mediaDir: stateDir + "/vault-media"

    // ── Active spaghettification swallow/re-absorb animations (#1, #2) ──────
    property var swallowQueue: []
    property real tetherPhase: 0.0
    property real tetherAlpha: 0.0
    property string dragPreviewLabel: ""
    property string dragPreviewKind: "file"
    property string dragPreviewImage: ""
    property string dragPreviewIcon: "󰈔"
    property int nextSeq: 1

    // ── Popup geometry ──────────────────────────────────────────────────────
    readonly property int cols: 2
    readonly property int cardW: 166
    readonly property int cardH: 130
    readonly property int gridSpacing: 10
    readonly property int headerH: 46
    readonly property int pad: 14
    readonly property int panelW: pad * 2 + cols * cardW + (cols - 1) * gridSpacing
    readonly property int rowsCount: Math.max(1, Math.ceil(items.length / cols))
    readonly property int bodyH: items.length === 0 ? 140 : Math.min(440, rowsCount * cardH + Math.max(0, rowsCount - 1) * gridSpacing + 4)
    readonly property int panelH: headerH + bodyH + pad * 2

    // ── Helpers ─────────────────────────────────────────────────────────────
    function extOf(name) {
        const idx = String(name || "").lastIndexOf(".");
        return idx >= 0 ? String(name).substring(idx + 1).toLowerCase() : "";
    }

    function isImageExt(ext) {
        return /^(png|jpg|jpeg|webp|gif|svg|bmp|avif|ico|tiff|tif)$/.test(String(ext || "").toLowerCase());
    }

    function isUrlString(s) {
        return /^https?:\/\/\S+$/i.test(String(s || "").trim());
    }

    function cleanUrlString(rawUrl) {
        const s = String(rawUrl || "").trim();
        const qIdx = s.indexOf("?");
        if (qIdx < 0) return s;
        const hashIdx = s.indexOf("#", qIdx);
        const base = s.slice(0, qIdx);
        const query = hashIdx >= 0 ? s.slice(qIdx + 1, hashIdx) : s.slice(qIdx + 1);
        const frag = hashIdx >= 0 ? s.slice(hashIdx) : "";
        const dropRe = /^(utm_|fbclid|gclid|gbraid|wbraid|mc_|igshid|igsh|si|ref|ref_src|yclid|spm|mkt_tok|_hs)/i;
        const kept = query.split("&").filter(part => {
            const k = part.split("=")[0];
            return k && !dropRe.test(k);
        });
        return base + (kept.length > 0 ? "?" + kept.join("&") : "") + frag;
    }

    function decodeFileUri(uri) {
        let p = String(uri || "").replace(/^file:\/\//, "");
        try { p = decodeURIComponent(p); } catch (e) {}
        return p;
    }

    function shortDomain(urlStr) {
        try {
            const m = String(urlStr).match(/^https?:\/\/(?:www\.)?([^\/?#]+)(.*)$/i);
            if (!m) return { host: "Link", path: urlStr };
            return { host: m[1], path: m[2] && m[2] !== "/" ? m[2] : m[1] };
        } catch (e) {
            return { host: "Link", path: String(urlStr) };
        }
    }

    function defaultColorForItem(item) {
        if (!item) return "#fab387";
        if (item.kind === "url") return "#89dceb";
        if (item.kind === "text") return "#c8d0e2";
        const ext = String(item.ext || "").toLowerCase();
        if (isImageExt(ext)) return "#f5c2e7";
        if (/^(mp4|mkv|webm|mov|avi|flv)$/.test(ext)) return "#fab387";
        if (/^(mp3|flac|wav|ogg|m4a|opus)$/.test(ext)) return "#dde3f0";
        if (ext === "pdf") return "#f38ba8";
        if (/^(zip|tar|gz|xz|zst|7z|rar|bz2)$/.test(ext)) return "#f9e2af";
        if (/^(js|ts|tsx|jsx|py|rs|go|cpp|c|h|hpp|qml|json|toml|yaml|yml|sh|lua|css|html|md)$/.test(ext)) return "#a6e3a1";
        return "#89dceb";
    }

    function iconForItem(item) {
        if (!item) return "󰈔";
        if (item.kind === "url") return "󰖟";
        if (item.kind === "text") return "󰦨";
        const ext = String(item.ext || "").toLowerCase();
        if (isImageExt(ext)) return "󰋩";
        if (/^(mp4|mkv|webm|mov|avi|flv)$/.test(ext)) return "󰕧";
        if (/^(mp3|flac|wav|ogg|m4a|opus)$/.test(ext)) return "󰝚";
        if (ext === "pdf") return "󰈦";
        if (/^(zip|tar|gz|xz|zst|7z|rar|bz2)$/.test(ext)) return "󰗄";
        if (/^(js|ts|tsx|jsx|py|rs|go|cpp|c|h|hpp|qml|json|toml|yaml|yml|sh|lua|css|html|md)$/.test(ext)) return "󰅩";
        if (/^(txt|doc|docx|odt|rtf|csv)$/.test(ext)) return "󰈙";
        if (item.kind === "folder") return "󰉋";
        return "󰈔";
    }

    function buildEntryFromUri(rawUri) {
        const s = String(rawUri || "").trim();
        if (!s) return null;
        if (s.startsWith("file://")) {
            const path = decodeFileUri(s);
            const cleanPath = path.replace(/\/+$/, "");
            const slash = cleanPath.lastIndexOf("/");
            const base = slash >= 0 ? cleanPath.substring(slash + 1) : cleanPath;
            const ext = extOf(base);
            const isImg = isImageExt(ext);
            const entry = {
                id: "eh_" + Date.now() + "_" + (nextSeq++),
                kind: isImg ? "image" : "file",
                uri: s,
                path: cleanPath,
                text: s,
                title: base || cleanPath,
                subtitle: ext ? ext.toUpperCase() : "FILE",
                ext: ext,
                managed: cleanPath.indexOf(mediaDir + "/") === 0,
                addedAt: Date.now(),
                accentHex: ""
            };
            entry.accentHex = defaultColorForItem(entry);
            return entry;
        }
        if (isUrlString(s)) {
            const d = shortDomain(s);
            return {
                id: "eh_" + Date.now() + "_" + (nextSeq++),
                kind: "url",
                uri: s,
                path: "",
                text: s,
                title: d.host,
                subtitle: d.path.length > 32 ? d.path.slice(0, 32) + "…" : d.path,
                ext: "url",
                managed: false,
                addedAt: Date.now(),
                accentHex: "#89dceb"
            };
        }
        return buildEntryFromText(s);
    }

    function buildEntryFromText(rawText) {
        const s = String(rawText || "").trim();
        if (!s) return null;
        if (s.startsWith("file://") || isUrlString(s)) return buildEntryFromUri(s);
        if (/^\/[^\n]+$/.test(s)) {
            const encoded = "file://" + s.split("/").map(seg => encodeURIComponent(seg)).join("/");
            return buildEntryFromUri(encoded);
        }
        const oneLine = s.replace(/\s+/g, " ");
        return {
            id: "eh_" + Date.now() + "_" + (nextSeq++),
            kind: "text",
            uri: "",
            path: "",
            text: s,
            title: oneLine.length > 36 ? oneLine.slice(0, 36) + "…" : oneLine,
            subtitle: s.length + " chars",
            ext: "txt",
            managed: false,
            addedAt: Date.now(),
            accentHex: "#b4befe"
        };
    }

    function dedupeKey(entry) {
        if (!entry) return "";
        return entry.uri ? entry.uri : ("text:" + entry.text);
    }

    // ── Image Dominant Color Sampling (#3) ──────────────────────────────────
    property var colorSampleQueue: []

    function enqueueColorSample(entry) {
        if (!entry || entry.kind !== "image" || !entry.path) return;
        const q = colorSampleQueue.slice();
        q.push({ id: entry.id, path: entry.path });
        colorSampleQueue = q;
        runNextColorSample();
    }

    function runNextColorSample() {
        if (colorSampleProc.running || colorSampleQueue.length === 0) return;
        const job = colorSampleQueue[0];
        colorSampleProc.targetId = job.id;
        colorSampleProc.command = ["sh", "-c", "magick \"$1\" -resize 1x1\\! -format '%[hex:u]' info: 2>/dev/null | head -c 6", "_", job.path];
        colorSampleProc.running = true;
    }

    Process {
        id: colorSampleProc
        property string targetId: ""
        stdout: StdioCollector {
            onStreamFinished: {
                const raw = String(text || "").trim().replace(/[^0-9a-fA-F]/g, "");
                if (raw.length === 6) {
                    const hex = "#" + raw.toLowerCase();
                    const next = vault.items.slice();
                    let changed = false;
                    for (let i = 0; i < next.length; i++) {
                        if (next[i].id === colorSampleProc.targetId) {
                            const upd = Object.assign({}, next[i]);
                            upd.accentHex = hex;
                            next[i] = upd;
                            changed = true;
                            break;
                        }
                    }
                    if (changed) {
                        vault.items = next;
                        vault.saveItems();
                    }
                }
            }
        }
        onExited: {
            const q = vault.colorSampleQueue.slice();
            q.shift();
            vault.colorSampleQueue = q;
            vault.runNextColorSample();
        }
    }

    // ── Stash / Remove / Clear / Vaporize ───────────────────────────────────
    function commitEntry(entry, withSwallow, idxOffset, originX, originY) {
        if (!entry) return;
        const key = dedupeKey(entry);
        const next = [];
        for (let i = 0; i < items.length; i++) {
            if (dedupeKey(items[i]) !== key) next.push(items[i]);
        }
        next.unshift(entry);
        if (next.length > 24) {
            const dropped = next.splice(24);
            for (let j = 0; j < dropped.length; j++) maybeDeleteManaged(dropped[j]);
        }
        items = next;
        saveItems();
        if (entry.kind === "image") enqueueColorSample(entry);
        if (withSwallow) {
            spawnSwallow(entry, idxOffset || 0, originX, originY, false);
        } else if (orbRef) {
            orbRef.triggerSwallow();
        }
        if (idxOffset === 0 || typeof idxOffset === "undefined") {
            rippleRequested("normal", 1.25);
        }
        showStatus("Stashed " + entry.title, 1500);
    }

    function cardOriginForIndex(idx) {
        const col = idx % cols;
        const row = Math.floor(idx / cols);
        const cardYFromTop = headerH + pad + row * (cardH + gridSpacing) + cardH * 0.5;
        const popupTopInVortex = vortexH - Math.max(204, panelH + 46) + (Math.max(204, panelH + 46) - panelH - 12);
        return {
            x: leftRailWidth + 14 + pad + col * (cardW + gridSpacing) + cardW * 0.5,
            y: Math.max(24, Math.min(vortexH - 24, popupTopInVortex + cardYFromTop))
        };
    }

    function removeItem(itemId, isVaporize) {
        const next = [];
        let removedEntry = null;
        let removedIdx = 0;
        for (let i = 0; i < items.length; i++) {
            if (items[i].id === itemId) {
                removedEntry = items[i];
                removedIdx = i;
                maybeDeleteManaged(items[i]);
            } else {
                next.push(items[i]);
            }
        }
        if (!removedEntry) return;
        items = next;
        saveItems();

        // Orbital re-absorb animation (#2) or vaporize blast (#10)
        const pt = cardOriginForIndex(removedIdx);
        spawnSwallow(removedEntry, 0, isVaporize ? dragCursorX : pt.x, isVaporize ? dragCursorY : pt.y, true);
        if (orbRef) {
            if (isVaporize) orbRef.triggerVaporize();
            else orbRef.triggerSwallow();
        }
        rippleRequested("critical", isVaporize ? 1.35 : 1.05);
        showStatus(isVaporize ? "Vaporized!" : "Absorbed", 1100);
    }

    function clearAll() {
        if (items.length === 0) return;
        const lim = Math.min(6, items.length);
        for (let i = 0; i < lim; i++) {
            const pt = cardOriginForIndex(i);
            spawnSwallow(items[i], i, pt.x, pt.y, true);
        }
        for (let i = 0; i < items.length; i++) maybeDeleteManaged(items[i]);
        items = [];
        saveItems();
        if (orbRef) orbRef.triggerVaporize();
        rippleRequested("critical", 1.45);
        showStatus("Singularity cleared", 1300);
    }

    function maybeDeleteManaged(entry) {
        if (entry && entry.managed && entry.path && entry.path.indexOf(mediaDir + "/") === 0) {
            Quickshell.execDetached(["rm", "-f", entry.path]);
        }
    }

    function showStatus(msg, ms) {
        statusHint = msg;
        statusTimer.interval = ms || 1400;
        statusTimer.restart();
    }

    Timer {
        id: statusTimer
        repeat: false
        onTriggered: vault.statusHint = ""
    }

    // ── Drag preview extraction & handlers ──────────────────────────────────
    function extractPreview(drag) {
        if (!drag) return;
        if (drag.hasUrls && drag.urls && drag.urls.length > 0) {
            const u = String(drag.urls[0]);
            const e = buildEntryFromUri(u);
            if (e) {
                dragPreviewLabel = drag.urls.length > 1 ? (e.title + " +" + (drag.urls.length - 1)) : e.title;
                dragPreviewKind = e.kind;
                dragPreviewImage = e.kind === "image" ? e.uri : "";
                dragPreviewIcon = iconForItem(e);
                return;
            }
        }
        if (drag.hasText && drag.text) {
            const e = buildEntryFromText(String(drag.text));
            if (e) {
                dragPreviewLabel = e.title;
                dragPreviewKind = e.kind;
                dragPreviewImage = e.kind === "image" ? e.uri : "";
                dragPreviewIcon = iconForItem(e);
                return;
            }
        }
        dragPreviewLabel = "Drop to stash";
        dragPreviewKind = "file";
        dragPreviewImage = "";
        dragPreviewIcon = "󰈔";
    }

    Timer {
        id: dragExitTimer
        interval: 60
        repeat: false
        onTriggered: {
            vault.dragOverOrb = false;
            vault.hasDragCursor = false;
        }
    }

    function handleDragEnter(drag, vx, vy) {
        dragExitTimer.stop();
        openDelayTimer.stop();
        closeDelayTimer.stop();
        if (!isInternalDrag && !pinned && open) open = false;
        dragOverOrb = true;
        if (typeof vx === "number" && typeof vy === "number") {
            dragCursorX = Math.max(8, Math.min(340, vx));
            dragCursorY = Math.max(8, Math.min(vortexH - 8, vy));
            hasDragCursor = true;
        }
        if (isInternalDrag) {
            dragPreviewLabel = "Vaporize " + draggingItemLabel;
        } else {
            extractPreview(drag);
        }
    }

    function handleDragMove(drag, vx, vy) {
        dragExitTimer.stop();
        openDelayTimer.stop();
        if (!isInternalDrag && !pinned && open) open = false;
        dragOverOrb = true;
        if (typeof vx === "number" && typeof vy === "number") {
            dragCursorX = Math.max(8, Math.min(340, vx));
            dragCursorY = Math.max(8, Math.min(vortexH - 8, vy));
            hasDragCursor = true;
        }
    }

    function handleDragExit() {
        dragExitTimer.restart();
    }

    function handleDrop(drop, vx, vy) {
        dragExitTimer.stop();
        openDelayTimer.stop();
        dragOverOrb = false;
        dragOverCard = false;
        hasDragCursor = false;

        // Drag-to-Delete ("Vaporize") when dropping a shelf card back onto the orb (#10)
        if (isInternalDrag) {
            const vid = draggingItemId;
            draggingItemId = "";
            draggingItemLabel = "";
            draggingOut = false;
            removeItem(vid, true);
            return;
        }

        if (!pinned && open) open = false;
        swallowCooldownTimer.restart();

        const hasPt = (typeof vx === "number" && typeof vy === "number");
        const dropX = hasPt ? Math.max(24, Math.min(300, vx)) : -1;
        const dropY = hasPt ? Math.max(16, Math.min(vortexH - 16, vy)) : -1;
        let added = 0;
        if (drop.hasUrls && drop.urls && drop.urls.length > 0) {
            for (let i = 0; i < drop.urls.length; i++) {
                const entry = buildEntryFromUri(String(drop.urls[i]));
                if (entry) {
                    commitEntry(entry, true, added, dropX, dropY);
                    added++;
                }
            }
        } else if (drop.hasText && drop.text) {
            const lines = String(drop.text).split(/\r?\n/).map(l => l.trim()).filter(l => l.length > 0 && !l.startsWith("#"));
            if (lines.length > 1 && lines.every(l => l.startsWith("file://") || isUrlString(l))) {
                for (let i = 0; i < lines.length; i++) {
                    const entry = buildEntryFromUri(lines[i]);
                    if (entry) {
                        commitEntry(entry, true, added, dropX, dropY);
                        added++;
                    }
                }
            } else {
                const entry = buildEntryFromText(String(drop.text));
                if (entry) {
                    commitEntry(entry, true, 0, dropX, dropY);
                    added++;
                }
            }
        }
        if (added === 0 && orbRef) orbRef.triggerSwallow();
    }

    // ── Spaghettification Spiral Swallow / Re-Absorb Queue ──────────────────
    function spawnSwallow(entry, staggerIdx, originX, originY, isReverse) {
        swallowCooldownTimer.restart();
        const cx = 16;
        const cy = orbCenterY;
        let angle = -0.55 - (staggerIdx * 0.45) + (Math.random() - 0.5) * 0.30;
        let dist = 138 + staggerIdx * 18;
        if (typeof originX === "number" && originX >= 0 && typeof originY === "number" && originY >= 0) {
            const dx = originX - cx;
            const dy = (originY - cy) / 0.78;
            angle = Math.atan2(dy, dx) + staggerIdx * 0.25;
            dist = Math.max(88, Math.min(240, Math.hypot(dx, dy) + (isReverse ? 10 : 38)));
        }
        const next = swallowQueue.slice();
        next.push({
            id: (entry ? entry.id : "x") + "_" + (nextSeq++),
            t: -staggerIdx * 0.11,
            startAngle: angle,
            startDist: dist,
            label: entry ? (entry.title || "Item") : "Item",
            kind: entry ? (entry.kind || "file") : "file",
            imageUri: (entry && entry.kind === "image") ? entry.uri : "",
            icon: iconForItem(entry),
            isReverse: Boolean(isReverse),
            accentHex: (entry && entry.accentHex) ? entry.accentHex : "",
            notified: false,
            trail: []
        });
        swallowQueue = next;
    }

    FrameAnimation {
        running: vault.overlayVisible
        onTriggered: {
            const dt = Math.min(0.05, Math.max(0.0, frameTime));
            vault.tetherPhase += dt * ((vault.isDragHovering || vault.vaporizeHover) ? 5.2 : 2.2);
            const tTarget = (vault.isDragHovering || vault.vaporizeHover) ? 1.0 : 0.0;
            vault.tetherAlpha += (tTarget - vault.tetherAlpha) * Math.min(1.0, dt * 11.0);
            if (tTarget === 0.0 && vault.tetherAlpha <= 0.01) vault.tetherAlpha = 0.0;

            if (vault.swallowQueue.length > 0) {
                const updated = [];
                const cx = 16;
                const cy = vault.orbCenterY;
                for (let i = 0; i < vault.swallowQueue.length; i++) {
                    const s = vault.swallowQueue[i];
                    const nt = s.t + dt * (s.isReverse ? 0.52 : 0.42);
                    if (nt >= 1.0) {
                        if (!s.notified && vault.orbRef) vault.orbRef.triggerSwallow();
                        continue;
                    }
                    const clT = Math.max(0.0, nt);
                    const spinMult = s.isReverse ? -3.4 : 3.85;
                    const r = s.startDist * Math.pow(1.0 - clT, 1.32);
                    const a = s.startAngle + clT * clT * Math.PI * spinMult;
                    const px = cx + Math.cos(a) * r;
                    const py = cy + Math.sin(a) * r * 0.78;
                    const tr = nt > 0.0 ? s.trail.concat([{ x: px, y: py }]) : s.trail;
                    if (tr.length > 18) tr.splice(0, tr.length - 18);

                    let notified = s.notified;
                    if (!notified && nt > 0.86) {
                        notified = true;
                        if (vault.orbRef) vault.orbRef.triggerSwallow();
                    }
                    updated.push({
                        id: s.id,
                        t: nt,
                        startAngle: s.startAngle,
                        startDist: s.startDist,
                        label: s.label,
                        kind: s.kind,
                        imageUri: s.imageUri,
                        icon: s.icon,
                        isReverse: s.isReverse,
                        accentHex: s.accentHex,
                        notified: notified,
                        trail: tr
                    });
                }
                vault.swallowQueue = updated;
            }
            if (vortexCanvas.visible) vortexCanvas.requestPaint();
        }
    }

    // ── Open / Close hover state machine ────────────────────────────────────
    Timer {
        id: swallowCooldownTimer
        interval: 2600
        repeat: false
        onTriggered: vault.syncHoverState()
    }

    Timer {
        id: openDelayTimer
        interval: 220
        repeat: false
        onTriggered: {
            if (vault.orbHovered && !vault.open && !vault.isDragHovering && !vault.swallowActive && !vault.isInternalDrag) {
                vault.openVault();
            }
        }
    }

    Timer {
        id: closeDelayTimer
        interval: 260
        repeat: false
        onTriggered: {
            if (!vault.pinned && !vault.orbHovered && !vault.cardHovered && !vault.isDragHovering && !vault.draggingOut) {
                vault.open = false;
            }
        }
    }

    function openVault() {
        closeDelayTimer.stop();
        if (isDragHovering || swallowActive) return;
        if (!open) {
            open = true;
            ejectAnimT = 0.0;
            ejectAnim.restart();
            if (orbRef) orbRef.triggerEject();
            rippleRequested("info", 1.15);
        }
    }

    function closeVault() {
        openDelayTimer.stop();
        pinned = false;
        open = false;
    }

    function togglePin() {
        if (!open) {
            swallowCooldownTimer.stop();
            pinned = true;
            openVault();
        } else if (!pinned) {
            pinned = true;
            showStatus("Pinned across workspaces", 1300);
        } else {
            pinned = false;
            open = false;
        }
    }

    function syncHoverState() {
        if (isDragHovering || swallowActive) {
            openDelayTimer.stop();
            closeDelayTimer.stop();
            if (isDragHovering && !isInternalDrag && !pinned && open) open = false;
            return;
        }
        if (orbHovered || cardHovered) {
            closeDelayTimer.stop();
            if (orbHovered && !open && !isInternalDrag) {
                openDelayTimer.restart();
            }
        } else {
            openDelayTimer.stop();
            if (open && !pinned && !draggingOut) {
                closeDelayTimer.restart();
            }
        }
    }

    onOrbHoveredChanged: syncHoverState()
    onCardHoveredChanged: syncHoverState()
    onIsDragHoveringChanged: syncHoverState()
    onDraggingOutChanged: {
        if (!draggingOut) syncHoverState();
    }

    NumberAnimation {
        id: ejectAnim
        target: vault
        property: "ejectAnimT"
        from: 0.0
        to: 1.0
        duration: 850
        easing.type: Easing.OutCubic
    }

    // ── Clipboard Stash, Region Capture (#13), & Quick Actions (#8) ─────────
    Process {
        id: stashClipProc
        command: ["sh", "-c",
            "types=$(wl-paste --list-types 2>/dev/null || true); " +
            "mkdir -p \"$HOME/.local/state/quickshell/vault-media\"; " +
            "if printf '%s\n' \"$types\" | grep -qx 'image/png'; then " +
            "  out=\"$HOME/.local/state/quickshell/vault-media/clip-$(date +%s%3N).png\"; " +
            "  wl-paste --type image/png > \"$out\" 2>/dev/null && printf 'FILE:%s\n' \"file://$out\"; " +
            "elif printf '%s\n' \"$types\" | grep -qx 'image/jpeg'; then " +
            "  out=\"$HOME/.local/state/quickshell/vault-media/clip-$(date +%s%3N).jpg\"; " +
            "  wl-paste --type image/jpeg > \"$out\" 2>/dev/null && printf 'FILE:%s\n' \"file://$out\"; " +
            "elif printf '%s\n' \"$types\" | grep -qx 'image/webp'; then " +
            "  out=\"$HOME/.local/state/quickshell/vault-media/clip-$(date +%s%3N).webp\"; " +
            "  wl-paste --type image/webp > \"$out\" 2>/dev/null && printf 'FILE:%s\n' \"file://$out\"; " +
            "elif printf '%s\n' \"$types\" | grep -qx 'text/uri-list'; then " +
            "  wl-paste --type text/uri-list 2>/dev/null | tr -d '\\r' | grep -v '^#' | grep -v '^$' | sed 's/^/FILE:/'; " +
            "else " +
            "  t=$(wl-paste --no-newline 2>/dev/null || true); " +
            "  [ -n \"$t\" ] && printf 'TEXT:%s' \"$t\"; " +
            "fi"
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                const raw = String(text || "");
                if (!raw.trim()) {
                    vault.showStatus("Clipboard is empty", 1200);
                    return;
                }
                if (raw.indexOf("FILE:") === 0) {
                    const lines = raw.split("\n").filter(l => l.indexOf("FILE:") === 0).map(l => l.slice(5).trim()).filter(Boolean);
                    for (let i = 0; i < lines.length; i++) {
                        const e = vault.buildEntryFromUri(lines[i]);
                        if (e) vault.commitEntry(e, true, i);
                    }
                } else if (raw.indexOf("TEXT:") === 0) {
                    const e = vault.buildEntryFromText(raw.slice(5));
                    if (e) vault.commitEntry(e, true, 0);
                }
            }
        }
    }

    function stashClipboard() {
        if (!stashClipProc.running) stashClipProc.running = true;
    }

    // Live Region Screenshot Capture straight into Black Hole (#13)
    property bool captureRestorePin: false

    Timer {
        id: captureDelayTimer
        interval: 180
        repeat: false
        onTriggered: {
            if (!captureProc.running) captureProc.running = true;
        }
    }

    Process {
        id: captureProc
        command: ["sh", "-c",
            "mkdir -p \"$HOME/.local/state/quickshell/vault-media\"; " +
            "geom=$(slurp 2>/dev/null) || exit 0; " +
            "out=\"$HOME/.local/state/quickshell/vault-media/snap-$(date +%s%3N).png\"; " +
            "grim -g \"$geom\" \"$out\" 2>/dev/null && printf 'FILE:%s\n' \"file://$out\""
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                const raw = String(text || "").trim();
                if (raw.indexOf("FILE:") === 0) {
                    const uri = raw.slice(5).trim();
                    const e = vault.buildEntryFromUri(uri);
                    if (e) vault.commitEntry(e, true, 0, 175, vault.orbCenterY - 95);
                }
            }
        }
    }

    function captureRegion() {
        captureRestorePin = pinned;
        openDelayTimer.stop();
        open = false;
        captureDelayTimer.restart();
    }

    // KDE Connect share (#8)
    Process {
        id: phoneShareProc
        stdout: StdioCollector {
            onStreamFinished: {
                const out = String(text || "").trim();
                if (out === "OK") vault.showStatus("Sent to phone", 1500);
                else vault.showStatus("No phone reachable", 1600);
            }
        }
    }

    function sendToPhone(item) {
        if (!item || !item.path) return;
        if (phoneShareProc.running) return;
        phoneShareProc.command = ["sh", "-c",
            "dev=$(kdeconnect-cli -a --id-only 2>/dev/null | head -n1); " +
            "if [ -n \"$dev\" ]; then kdeconnect-cli -d \"$dev\" --share \"$1\" >/dev/null 2>&1 && echo OK || echo FAIL; else echo NONE; fi",
            "_", item.path
        ];
        phoneShareProc.running = true;
    }

    function annotateImage(item) {
        if (!item || !item.path) return;
        Quickshell.execDetached(["satty", "--filename", item.path]);
        showStatus("Opened in Satty", 1200);
    }

    function revealInNautilus(item) {
        if (!item || !item.path) return;
        Quickshell.execDetached(["nautilus", "--select", item.path]);
    }

    function copyPathOrCleanUrl(item) {
        if (!item) return;
        if (item.kind === "url") {
            const clean = cleanUrlString(item.uri || item.text || "");
            Quickshell.execDetached(["wl-copy", clean]);
            showStatus("Copied clean URL", 1300);
        } else {
            Quickshell.execDetached(["wl-copy", item.path || item.text || ""]);
            showStatus("Copied path", 1200);
        }
        toastItemId = item.id;
        toastResetTimer.restart();
    }

    function copyItem(item) {
        if (!item) return;
        if (item.kind === "image" && item.path) {
            const mime = item.ext === "jpg" || item.ext === "jpeg" ? "image/jpeg"
                : (item.ext === "webp" ? "image/webp" : "image/png");
            Quickshell.execDetached(["sh", "-c", "wl-copy --type \"$1\" < \"$2\"", "_", mime, item.path]);
        } else if (item.kind === "file" && item.uri) {
            Quickshell.execDetached(["wl-copy", "--type", "text/uri-list", item.uri + "\r\n"]);
        } else {
            Quickshell.execDetached(["wl-copy", item.uri || item.text || ""]);
        }
        toastItemId = item.id;
        toastResetTimer.restart();
    }

    function openItem(item) {
        if (!item) return;
        const target = item.path || item.uri || "";
        if (target) Quickshell.execDetached(["xdg-open", target]);
    }

    function buildBundleMime() {
        const uris = [];
        const texts = [];
        for (let i = 0; i < items.length; i++) {
            const d = items[i];
            if (!d) continue;
            if (d.uri) uris.push(d.uri);
            texts.push(d.uri || d.text || "");
        }
        const m = {};
        if (uris.length > 0) m["text/uri-list"] = uris.join("\r\n") + "\r\n";
        if (texts.length > 0) m["text/plain"] = texts.join("\n");
        return m;
    }

    Timer {
        id: toastResetTimer
        interval: 950
        repeat: false
        onTriggered: vault.toastItemId = ""
    }

    // ── Persistence ─────────────────────────────────────────────────────────
    function saveItems() {
        if (!loaded) return;
        Quickshell.execDetached(["mkdir", "-p", stateDir]);
        storeFile.setText(JSON.stringify(items, null, 2));
    }

    FileView {
        id: storeFile
        path: vault.storePath
        printErrors: false
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "[]"));
                if (Array.isArray(parsed)) {
                    vault.items = parsed;
                    for (let i = 0; i < Math.min(6, parsed.length); i++) {
                        if (parsed[i] && parsed[i].kind === "image" && !parsed[i].accentHex)
                            vault.enqueueColorSample(parsed[i]);
                    }
                }
            } catch (e) {
                vault.items = [];
            }
            vault.loaded = true;
        }
        onLoadFailed: {
            vault.items = [];
            vault.loaded = true;
        }
    }

    // ── IPC control ─────────────────────────────────────────────────────────
    IpcHandler {
        target: "eventhorizon"
        function toggle() {
            if (vault.open) vault.closeVault();
            else { vault.pinned = true; vault.openVault(); }
        }
        function open() { vault.pinned = true; vault.openVault(); }
        function close() { vault.closeVault(); }
        function stashClipboard() { vault.stashClipboard(); }
        function captureRegion() { vault.captureRegion(); }
        function clear() { vault.clearAll(); }
    }

    // ── Click-through Spaghettification Vortex Overlay (#1, #2, #5, #10) ────
    PanelWindow {
        id: vortexOverlay
        visible: vault.overlayVisible
        anchors {
            bottom: true
            left: true
        }
        margins {
            bottom: vault.bottomRailHeight
            left: 0
        }
        implicitWidth: 390
        implicitHeight: vault.vortexH
        color: "transparent"
        mask: Region {}

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-vortex"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

        Canvas {
            id: vortexCanvas
            anchors.fill: parent
            visible: vault.overlayVisible

            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);

                const cx = 16;
                const cy = vault.orbCenterY;
                const isVap = vault.vaporizeHover;
                const mainCol = isVap ? vault.cDanger : vault.cWarm;

                if (vault.tetherAlpha > 0.01) {
                    const aBase = vault.tetherAlpha;
                    ctx.save();
                    for (let arm = 0; arm < 3; arm++) {
                        ctx.beginPath();
                        const offset = arm * (Math.PI * 2 / 3) - vault.tetherPhase * (isVap ? -1.1 : 1.0);
                        for (let s = 0; s <= 26; s++) {
                            const f = s / 26;
                            const rad = 14 + f * 92;
                            const ang = offset + f * 3.1;
                            const x = cx + Math.cos(ang) * rad;
                            const y = cy + Math.sin(ang) * rad * 0.72;
                            if (s === 0) ctx.moveTo(x, y);
                            else ctx.lineTo(x, y);
                        }
                        const grad = ctx.createRadialGradient(cx, cy, 8, cx, cy, 110);
                        grad.addColorStop(0, Qt.rgba(mainCol.r, mainCol.g, mainCol.b, 0.78 * aBase));
                        grad.addColorStop(0.5, Qt.rgba(vault.cAccent.r, vault.cAccent.g, vault.cAccent.b, 0.35 * aBase));
                        grad.addColorStop(1, "rgba(255,255,255,0)");
                        ctx.strokeStyle = grad;
                        ctx.lineWidth = 1.6;
                        ctx.lineCap = "round";
                        ctx.stroke();
                    }

                    // Live curved gravitational tether beam reaching cursor (#1, #5)
                    if (vault.hasDragCursor) {
                        const tx = vault.dragCursorX;
                        const ty = vault.dragCursorY;
                        const mx = (cx + tx) * 0.5 - (ty - cy) * 0.25;
                        const my = (cy + ty) * 0.5 + (tx - cx) * 0.25;
                        ctx.beginPath();
                        ctx.moveTo(tx, ty);
                        ctx.quadraticCurveTo(mx, my, cx, cy);
                        const tGrad = ctx.createLinearGradient(tx, ty, cx, cy);
                        tGrad.addColorStop(0, Qt.rgba(isVap ? vault.cDanger.r : vault.cCool.r, isVap ? vault.cDanger.g : vault.cCool.g, isVap ? vault.cDanger.b : vault.cCool.b, 0.85 * aBase));
                        tGrad.addColorStop(0.6, Qt.rgba(mainCol.r, mainCol.g, mainCol.b, 0.90 * aBase));
                        tGrad.addColorStop(1, Qt.rgba(1.0, 0.96, 0.92, 0.95 * aBase));
                        ctx.strokeStyle = tGrad;
                        ctx.lineWidth = 2.0;
                        ctx.lineCap = "round";
                        ctx.stroke();

                        ctx.beginPath();
                        ctx.arc(tx, ty, 6 + Math.sin(vault.tetherPhase * 2.0) * 1.8, 0, Math.PI * 2);
                        ctx.strokeStyle = Qt.rgba(mainCol.r, mainCol.g, mainCol.b, 0.78 * aBase);
                        ctx.lineWidth = 1.4;
                        ctx.stroke();
                    }

                    for (let k = 0; k < 10; k++) {
                        const prog = (vault.tetherPhase * 0.28 + k * 0.1) % 1.0;
                        const rad = 12 + (1.0 - prog) * 86;
                        const ang = k * 1.9 + prog * 4.5 - vault.tetherPhase * 0.4;
                        const px = cx + Math.cos(ang) * rad;
                        const py = cy + Math.sin(ang) * rad * 0.72;
                        ctx.beginPath();
                        ctx.arc(px, py, 1.1 + prog * 1.4, 0, Math.PI * 2);
                        ctx.fillStyle = Qt.rgba(isVap ? vault.cDanger.r : vault.cCool.r, isVap ? vault.cDanger.g : vault.cCool.g, isVap ? vault.cDanger.b : vault.cCool.b, Math.sin(prog * Math.PI) * 0.8 * aBase);
                        ctx.fill();
                    }
                    ctx.restore();
                }

                // Spaghettification ribbon trails for dropped / re-absorbed items (#2)
                for (let i = 0; i < vault.swallowQueue.length; i++) {
                    const s = vault.swallowQueue[i];
                    if (s.t < 0 || !s.trail || s.trail.length < 2) continue;
                    const fade = Math.max(0, 1.0 - s.t * 0.85);
                    const tc = s.isReverse ? vault.cDanger : (s.accentHex ? Qt.color(s.accentHex) : vault.cWarm);
                    for (let j = 1; j < s.trail.length; j++) {
                        const f = j / s.trail.length;
                        ctx.beginPath();
                        ctx.moveTo(s.trail[j - 1].x, s.trail[j - 1].y);
                        ctx.lineTo(s.trail[j].x, s.trail[j].y);
                        ctx.strokeStyle = Qt.rgba(
                            tc.r * (1 - f) + 1.0 * f,
                            tc.g * (1 - f) + 0.96 * f,
                            tc.b * (1 - f) + 0.92 * f,
                            f * f * 0.88 * fade
                        );
                        ctx.lineWidth = 1.5 + f * 5.8 * (1.0 - s.t * 0.65);
                        ctx.lineCap = "round";
                        ctx.stroke();
                    }
                }
            }
        }

        // Live spaghettified ghost BEFORE you drop (#1)
        Item {
            id: preDropGhost
            visible: vault.isDragHovering && vault.hasDragCursor && !vault.isInternalDrag
            readonly property real cx: 16
            readonly property real cy: vault.orbCenterY
            readonly property real tx: vault.dragCursorX
            readonly property real ty: vault.dragCursorY
            readonly property real mx: (cx + tx) * 0.5 - (ty - cy) * 0.25
            readonly property real my: (cy + ty) * 0.5 + (tx - cx) * 0.25
            readonly property real u: 0.42 + 0.08 * Math.sin(vault.tetherPhase * 1.4)
            readonly property real inv: 1.0 - u
            readonly property real gx: inv * inv * tx + 2 * inv * u * mx + u * u * cx
            readonly property real gy: inv * inv * ty + 2 * inv * u * my + u * u * cy
            readonly property real angDeg: Math.atan2(cy - ty, cx - tx) * 180 / Math.PI
            readonly property real dist: Math.hypot(tx - cx, ty - cy)
            readonly property real pullAmt: Math.max(0.0, Math.min(1.0, 1.0 - dist / 220.0))

            x: gx - width / 2
            y: gy - height / 2
            width: 38
            height: 38
            opacity: vault.tetherAlpha * 0.82

            transform: [
                Scale {
                    origin.x: 19; origin.y: 19
                    xScale: 1.15 + preDropGhost.pullAmt * 0.85
                    yScale: Math.max(0.32, 0.78 - preDropGhost.pullAmt * 0.36)
                },
                Rotation {
                    origin.x: 19; origin.y: 19
                    angle: preDropGhost.angDeg
                }
            ]

            Rectangle {
                anchors.fill: parent
                radius: 8
                color: "#d9161924"
                border.width: 1.2
                border.color: vault.cWarm
                clip: true

                Image {
                    anchors.fill: parent
                    anchors.margins: 2
                    visible: vault.dragPreviewImage !== ""
                    source: vault.dragPreviewImage
                    sourceSize: Qt.size(76, 76)
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                }
                Text {
                    anchors.centerIn: parent
                    visible: vault.dragPreviewImage === ""
                    text: vault.dragPreviewIcon
                    color: vault.cText
                    font.pixelSize: 18
                    font.family: vault.barFont
                }
            }
        }

        // Stretched, spiraling ghost previews of items being swallowed or re-absorbed (#2)
        Repeater {
            model: vault.swallowQueue
            delegate: Item {
                required property var modelData
                readonly property real rawT: modelData.t
                readonly property real t: Math.max(0.0, Math.min(1.0, rawT))
                readonly property real cx: 16
                readonly property real cy: vault.orbCenterY
                readonly property real spinMult: modelData.isReverse ? -3.4 : 3.85
                readonly property real r: modelData.startDist * Math.pow(1.0 - t, 1.32)
                readonly property real ang: modelData.startAngle + t * t * Math.PI * spinMult
                readonly property real px: cx + Math.cos(ang) * r
                readonly property real py: cy + Math.sin(ang) * r * 0.78
                readonly property real tanAngDeg: (ang + (modelData.isReverse ? -Math.PI * 0.56 : Math.PI * 0.56)) * 180 / Math.PI
                readonly property real stretchX: 1.0 + Math.sin(t * Math.PI) * 1.45 + t * 0.45
                readonly property real squashY: Math.max(0.18, 1.0 - t * 0.80)

                visible: rawT >= 0.0
                x: px - width / 2
                y: py - height / 2
                width: 48
                height: 48
                opacity: rawT < 0.08 ? (rawT / 0.08) : Math.max(0.0, 1.0 - Math.pow(t, 2.2))

                transform: [
                    Scale {
                        origin.x: 24; origin.y: 24
                        xScale: stretchX * (1.0 - t * 0.52)
                        yScale: squashY * (1.0 - t * 0.52)
                    },
                    Rotation {
                        origin.x: 24; origin.y: 24
                        angle: tanAngDeg
                    }
                ]

                Rectangle {
                    anchors.fill: parent
                    radius: 10
                    color: "#e0161924"
                    border.width: 1.2
                    border.color: modelData.isReverse ? vault.cDanger : (t > 0.55 ? vault.cWarm : vault.cAccent)
                    clip: true

                    Image {
                        anchors.fill: parent
                        anchors.margins: 2
                        visible: modelData.imageUri !== ""
                        source: modelData.imageUri
                        sourceSize: Qt.size(96, 96)
                        fillMode: Image.PreserveAspectCrop
                        asynchronous: true
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: modelData.imageUri === ""
                        text: modelData.icon || "󰈔"
                        color: modelData.isReverse ? vault.cDanger : vault.cText
                        font.pixelSize: 22
                        font.family: vault.barFont
                    }
                }
            }
        }

        // Compact floating pill while hovering a drag or vaporizing a shelf card
        Rectangle {
            visible: (vault.dragOverOrb || vault.vaporizeHover) && vault.dragPreviewLabel !== ""
            x: 40
            y: Math.max(6, Math.min(parent.height - height - 6, vault.orbCenterY - height / 2))
            height: 28
            width: Math.min(230, dragPillRow.implicitWidth + 18)
            radius: 14
            color: "#de10121a"
            border.width: 1
            border.color: vault.vaporizeHover ? vault.cDanger : vault.cWarm

            Row {
                id: dragPillRow
                anchors.centerIn: parent
                spacing: 6

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: vault.vaporizeHover ? "󰩹" : "󰇮"
                    color: vault.vaporizeHover ? vault.cDanger : vault.cWarm
                    font.pixelSize: 13
                    font.family: vault.barFont
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: vault.dragPreviewLabel
                    color: vault.cText
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    font.family: vault.barFont
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    width: Math.min(180, implicitWidth)
                }
            }
        }
    }

    // ── Ejected Event Horizon Object Shelf Popup (SDF metaball from leftRail) ─
    // Exposed bridge geometry so frameBgWin renders the vault inside the unified bar glass
    readonly property bool panelBridgeVisible: vaultMetaball.isVisible
    readonly property real panelBridgeCX: vaultMetaball.cardCX
    readonly property real panelBridgeCY: vaultMetaball.cardCY
    readonly property real panelBridgeW: vaultMetaball.drawW
    readonly property real panelBridgeH: vaultMetaball.drawH
    readonly property real panelBridgeR: vaultMetaball.dynamicRadius
    readonly property real panelBridgeFillet: vaultMetaball.curFillet
    readonly property real panelWinHeight: vaultPopup.height

    PanelWindow {
        id: vaultPopup
        visible: vault.popupVisible
        anchors {
            left: true
            bottom: true
        }
        margins {
            left: vault.leftRailWidth
            bottom: vault.bottomRailHeight
        }
        implicitWidth: vault.panelW + 52
        implicitHeight: Math.max(204, vault.panelH + 46)
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-vault"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

        MetaballBridge {
            id: vaultMetaball
            anchors.fill: parent
            edge: 1
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: vault.open
            targetWidth: vault.panelW
            targetHeight: vault.panelH
            targetCenter: height - vault.panelH / 2
            anchorPos: height - vault.orbAnchorFromBottom
            anchorHalfWidth: 20
            cardRadius: 20
            fillColor: vault.cPillBg
            borderColor: "transparent"
            accentColor: vault.vaporizeHover ? vault.cDanger : (vault.isDragHovering ? vault.cWarm : vault.cCool)
        }

        Rectangle {
            id: vaultCard
            width: vault.panelW
            height: vault.panelH
            x: vaultMetaball.contentX + vaultMetaball.contentOffsetX
            y: vaultMetaball.contentY
            radius: 18
            color: "transparent"
            transformOrigin: Item.BottomLeft
            scale: vaultMetaball.contentScale
            opacity: vaultMetaball.contentOpacity * (vault.draggingOut ? 0.50 : 1.0)
            Behavior on opacity { NumberAnimation { duration: 150 } }

            HoverHandler {
                onHoveredChanged: vault.cardHovered = hovered
            }

            // Drop directly onto the open shelf too
            DropArea {
                anchors.fill: parent
                onEntered: (drag) => {
                    if (vault.isInternalDrag) { drag.accepted = false; return; }
                    if (drag.hasUrls || drag.hasText || drag.hasHtml) {
                        drag.acceptProposedAction();
                        vault.dragOverCard = true;
                        vault.extractPreview(drag);
                    } else {
                        drag.accepted = false;
                    }
                }
                onExited: vault.dragOverCard = false
                onDropped: (drop) => {
                    if (vault.isInternalDrag) { drop.accepted = false; return; }
                    if (drop.hasUrls || drop.hasText || drop.hasHtml) {
                        drop.acceptProposedAction();
                        vault.handleDrop(drop, vault.leftRailWidth + drop.x, vault.vortexH - vaultPopup.implicitHeight + drop.y);
                    }
                }
            }

            Column {
                anchors.fill: parent
                anchors.margins: vault.pad
                spacing: 8

                // ── Header row ─────────────────────────────────────────────
                Item {
                    width: parent.width
                    height: 28

                    Row {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 7

                        Item {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16; height: 16
                            Rectangle {
                                anchors.centerIn: parent
                                width: 14; height: 5; radius: 2.5
                                color: "transparent"
                                border.width: 1
                                border.color: vault.vaporizeHover ? vault.cDanger : (vault.isDragHovering ? vault.cWarm : vault.cCool)
                                rotation: -20
                            }
                            Rectangle {
                                anchors.centerIn: parent
                                width: 7; height: 7; radius: 3.5
                                color: "#090b10"
                                border.width: 1
                                border.color: vault.vaporizeHover ? vault.cDanger : (vault.isDragHovering ? vault.cWarm : "#ccffffff")
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: vault.statusHint !== "" ? vault.statusHint : "Event Horizon"
                            color: vault.statusHint !== "" ? vault.cSuccess : vault.cText
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            font.family: vault.barFont
                            elide: Text.ElideRight
                            width: Math.min(140, implicitWidth)
                        }

                        Rectangle {
                            visible: vault.itemCount > 0 && vault.statusHint === ""
                            anchors.verticalCenter: parent.verticalCenter
                            height: 15
                            width: Math.max(18, hdrCount.implicitWidth + 8)
                            radius: 7.5
                            color: "#22ffffff"
                            Text {
                                id: hdrCount
                                anchors.centerIn: parent
                                text: String(vault.itemCount)
                                color: vault.cMuted
                                font.pixelSize: 9
                                font.weight: Font.Bold
                                font.family: vault.barFont
                            }
                        }
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4

                        // Multi-Item Bundle Drag ("Accretion Stack") (#9)
                        Item {
                            visible: vault.itemCount >= 2
                            width: 48; height: 24

                            Item {
                                id: bundleDragProxy
                                width: 48; height: 24
                                Drag.source: bundleDragProxy
                                Drag.active: bundleMouse.drag.active
                                Drag.dragType: Drag.Automatic
                                Drag.supportedActions: Qt.CopyAction
                                Drag.hotSpot.x: 24
                                Drag.hotSpot.y: 12
                                Drag.mimeData: vault.buildBundleMime()
                                Drag.onDragStarted: {
                                    vault.draggingBundle = true;
                                    vault.draggingOut = true;
                                }
                                Drag.onDragFinished: {
                                    bundleDragProxy.x = 0;
                                    bundleDragProxy.y = 0;
                                    vault.draggingBundle = false;
                                    vault.draggingOut = false;
                                }
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: 7
                                color: bundleMouse.containsMouse ? Qt.rgba(vault.cCool.r, vault.cCool.g, vault.cCool.b, 0.28) : "#14ffffff"
                                border.width: bundleMouse.containsMouse ? 1 : 0
                                border.color: vault.cCool

                                Row {
                                    anchors.centerIn: parent
                                    spacing: 3
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "󰆏"
                                        color: bundleMouse.containsMouse ? vault.cCool : vault.cText
                                        font.pixelSize: 11
                                        font.family: vault.barFont
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "All"
                                        color: bundleMouse.containsMouse ? vault.cCool : vault.cText
                                        font.pixelSize: 9
                                        font.weight: Font.DemiBold
                                        font.family: vault.barFont
                                    }
                                }
                            }

                            MouseArea {
                                id: bundleMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                drag.target: bundleDragProxy
                                drag.threshold: 4
                                onReleased: {
                                    if (!drag.active) {
                                        bundleDragProxy.x = 0;
                                        bundleDragProxy.y = 0;
                                    }
                                }
                            }
                        }

                        // Live Region Screenshot into Black Hole (#13)
                        Rectangle {
                            width: 24; height: 24; radius: 7
                            color: snapBtnMouse.containsMouse ? "#2effffff" : "#14ffffff"
                            Text {
                                anchors.centerIn: parent
                                text: "󰹑"
                                color: snapBtnMouse.containsMouse ? vault.cAccent : vault.cText
                                font.pixelSize: 12
                                font.family: vault.barFont
                            }
                            MouseArea {
                                id: snapBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: vault.captureRegion()
                            }
                        }

                        // + Stash clipboard
                        Rectangle {
                            width: 24; height: 24; radius: 7
                            color: clipBtnMouse.containsMouse ? "#2effffff" : "#14ffffff"
                            Text {
                                anchors.centerIn: parent
                                text: "󰐕"
                                color: clipBtnMouse.containsMouse ? vault.cAccent : vault.cText
                                font.pixelSize: 13
                                font.family: vault.barFont
                            }
                            MouseArea {
                                id: clipBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: vault.stashClipboard()
                            }
                        }

                        // Pin across workspaces
                        Rectangle {
                            width: 24; height: 24; radius: 7
                            color: vault.pinned
                                ? Qt.rgba(vault.cCool.r, vault.cCool.g, vault.cCool.b, 0.28)
                                : (pinBtnMouse.containsMouse ? "#2effffff" : "#14ffffff")
                            border.width: vault.pinned ? 1 : 0
                            border.color: vault.cCool
                            Text {
                                anchors.centerIn: parent
                                text: vault.pinned ? "󰐃" : "󰤱"
                                color: vault.pinned ? vault.cCool : (pinBtnMouse.containsMouse ? vault.cAccent : vault.cMuted)
                                font.pixelSize: 12
                                font.family: vault.barFont
                            }
                            MouseArea {
                                id: pinBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: vault.togglePin()
                            }
                        }

                        // Clear all (staggered vortex implode!)
                        Rectangle {
                            visible: vault.itemCount > 0
                            width: 24; height: 24; radius: 7
                            color: clrBtnMouse.containsMouse
                                ? Qt.rgba(vault.cDanger.r, vault.cDanger.g, vault.cDanger.b, 0.28)
                                : "#14ffffff"
                            Text {
                                anchors.centerIn: parent
                                text: "󰩹"
                                color: clrBtnMouse.containsMouse ? vault.cDanger : vault.cMuted
                                font.pixelSize: 12
                                font.family: vault.barFont
                            }
                            MouseArea {
                                id: clrBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: vault.clearAll()
                            }
                        }
                    }
                }

                // Subtle hairline divider
                Rectangle {
                    width: parent.width
                    height: 1
                    color: vault.vaporizeHover
                        ? Qt.rgba(vault.cDanger.r, vault.cDanger.g, vault.cDanger.b, 0.65)
                        : (vault.isDragHovering ? Qt.rgba(vault.cWarm.r, vault.cWarm.g, vault.cWarm.b, 0.55) : "#1fffffff")
                    Behavior on color { ColorAnimation { duration: 150 } }
                }

                // ── Empty dropzone state ───────────────────────────────────
                Item {
                    visible: vault.items.length === 0
                    width: parent.width
                    height: vault.bodyH

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 12
                        color: vault.isDragHovering ? Qt.rgba(vault.cWarm.r, vault.cWarm.g, vault.cWarm.b, 0.10) : "#0affffff"
                        border.width: 1
                        border.color: vault.isDragHovering ? vault.cWarm : "#20e6eaf2"

                        Column {
                            anchors.centerIn: parent
                            spacing: 7

                            Item {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 34; height: 24
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 30; height: 10; radius: 5
                                    color: "transparent"
                                    border.width: 1
                                    border.color: vault.isDragHovering ? vault.cWarm : vault.cMuted
                                    rotation: -18
                                }
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 14; height: 14; radius: 7
                                    color: "#0b0d14"
                                    border.width: 1
                                    border.color: vault.isDragHovering ? vault.cWarm : "#88e6eaf2"
                                }
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: vault.isDragHovering ? "Release to swallow into shelf" : "Drop files, images, or URLs"
                                color: vault.isDragHovering ? vault.cText : vault.cMuted
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                font.family: vault.barFont
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "Drag out on any workspace"
                                color: Qt.rgba(vault.cMuted.r, vault.cMuted.g, vault.cMuted.b, 0.72)
                                font.pixelSize: 9
                                font.family: vault.barFont
                            }
                        }
                    }
                }

                // ── Stashed Object Shelf Grid ──────────────────────────────
                GridView {
                    id: shelfGrid
                    visible: vault.items.length > 0
                    width: parent.width + vault.gridSpacing
                    height: vault.bodyH
                    cellWidth: vault.cardW + vault.gridSpacing
                    cellHeight: vault.cardH + vault.gridSpacing
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: vault.items

                    delegate: Item {
                        id: slot
                        required property int index
                        required property var modelData
                        width: vault.cardW
                        height: vault.cardH

                        readonly property real delayFrac: Math.min(0.45, slot.index * 0.065)
                        readonly property real localT: Math.max(0.0, Math.min(1.0, (vault.ejectAnimT - delayFrac) / (1.0 - delayFrac)))
                        readonly property real easeOut: 1.0 - Math.pow(1.0 - localT, 3.0)
                        readonly property bool isCopied: vault.toastItemId === modelData.id
                        readonly property bool showCardUI: cardMouse.containsMouse || rmMouse.containsMouse || actHover.hovered

                        opacity: easeOut
                        transform: [
                            Translate {
                                x: (1.0 - slot.easeOut) * -28
                                y: (1.0 - slot.easeOut) * 10
                            },
                            Scale {
                                origin.x: slot.width * 0.5
                                origin.y: slot.height * 0.5
                                xScale: 0.42 + slot.easeOut * 0.58
                                yScale: 0.42 + slot.easeOut * 0.58
                            }
                        ]

                        Rectangle {
                            id: cardBg
                            anchors.fill: parent
                            radius: 12
                            color: vault.draggingBundle
                                ? Qt.rgba(vault.cCool.r, vault.cCool.g, vault.cCool.b, 0.16)
                                : (slot.showCardUI ? "#26ffffff" : "#14ffffff")
                            border.width: 1
                            border.color: slot.isCopied
                                ? vault.cSuccess
                                : ((slot.showCardUI || vault.draggingBundle) ? (slot.modelData.accentHex || vault.cCool) : "#20e6eaf2")
                            Behavior on color { ColorAnimation { duration: 120 } }
                            Behavior on border.color { ColorAnimation { duration: 120 } }
                            clip: true

                            // Image thumbnail preview
                            Image {
                                id: cardThumb
                                visible: slot.modelData.kind === "image"
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.margins: 5
                                height: 92
                                source: slot.modelData.kind === "image" ? slot.modelData.uri : ""
                                sourceSize: Qt.size(332, 184)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                cache: true
                            }

                            // Non-image hero icon area
                            Rectangle {
                                visible: slot.modelData.kind !== "image"
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.margins: 5
                                height: 92
                                radius: 8
                                color: "#14090b10"

                                Text {
                                    anchors.centerIn: parent
                                    text: vault.iconForItem(slot.modelData)
                                    color: slot.modelData.accentHex || vault.cText
                                    font.pixelSize: 34
                                    font.family: vault.barFont
                                }

                                Rectangle {
                                    visible: Boolean(slot.modelData.subtitle && slot.modelData.kind !== "text")
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 4
                                    height: 14
                                    width: Math.min(82, extTxt.implicitWidth + 8)
                                    radius: 4
                                    color: "#9910121a"
                                    Text {
                                        id: extTxt
                                        anchors.centerIn: parent
                                        text: slot.modelData.kind === "url" ? "URL" : String(slot.modelData.ext || "FILE").toUpperCase()
                                        color: vault.cMuted
                                        font.pixelSize: 7
                                        font.weight: Font.Bold
                                        font.family: vault.barFont
                                    }
                                }
                            }

                            // Sampled color indicator dot (#3)
                            Rectangle {
                                visible: !slot.showCardUI
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.margins: 9
                                width: 6; height: 6; radius: 3
                                color: slot.modelData.accentHex || vault.cCool
                                opacity: 0.85
                            }

                            // Title / label footer
                            Text {
                                id: titleTxt
                                anchors.bottom: parent.bottom
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: 7
                                anchors.rightMargin: 7
                                anchors.bottomMargin: 7
                                text: slot.isCopied ? "Copied!" : String(slot.modelData.title || "")
                                color: slot.isCopied ? vault.cSuccess : vault.cText
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                font.family: vault.barFont
                                elide: Text.ElideMiddle
                                horizontalAlignment: Text.AlignHCenter
                            }

                            // Drag proxy for cross-workspace Drag & Drop AND drag-to-vaporize (#10)
                            Item {
                                id: dragProxy
                                property string ehItemId: slot.modelData.id
                                width: 48; height: 48
                                Drag.source: dragProxy
                                Drag.active: cardMouse.drag.active
                                Drag.dragType: Drag.Automatic
                                Drag.supportedActions: Qt.CopyAction
                                Drag.hotSpot.x: 24
                                Drag.hotSpot.y: 24
                                Drag.mimeData: {
                                    const d = slot.modelData;
                                    if (!d) return ({});
                                    if (d.kind === "image" || d.kind === "file" || d.kind === "url") {
                                        return ({
                                            "text/uri-list": d.uri + "\r\n",
                                            "text/plain": d.uri
                                        });
                                    }
                                    return ({ "text/plain": d.text || "" });
                                }
                                Drag.onDragStarted: {
                                    vault.draggingItemId = slot.modelData.id;
                                    vault.draggingItemLabel = slot.modelData.title || "item";
                                    vault.draggingOut = true;
                                }
                                Drag.onDragFinished: {
                                    dragProxy.x = 0;
                                    dragProxy.y = 0;
                                    vault.draggingItemId = "";
                                    vault.draggingItemLabel = "";
                                    vault.draggingOut = false;
                                }
                            }

                            MouseArea {
                                id: cardMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
                                drag.target: dragProxy
                                drag.threshold: 6

                                onClicked: (mouse) => {
                                    if (mouse.button === Qt.RightButton) {
                                        vault.removeItem(slot.modelData.id, false);
                                    } else if (mouse.button === Qt.MiddleButton) {
                                        vault.openItem(slot.modelData);
                                    } else {
                                        vault.copyItem(slot.modelData);
                                    }
                                }
                                onDoubleClicked: vault.openItem(slot.modelData)
                                onReleased: {
                                    if (!drag.active) {
                                        dragProxy.x = 0;
                                        dragProxy.y = 0;
                                    }
                                }
                            }

                            // Quick-action hover strip (#8)
                            Rectangle {
                                id: actionStrip
                                visible: slot.showCardUI && !slot.isCopied
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 36
                                height: 24
                                width: actRow.implicitWidth + 10
                                radius: 12
                                color: "#dd0f1119"
                                border.width: 1
                                border.color: "#33e6eaf2"
                                z: 5

                                HoverHandler { id: actHover }

                                Row {
                                    id: actRow
                                    anchors.centerIn: parent
                                    spacing: 4

                                    // Satty annotate (images only)
                                    Rectangle {
                                        visible: slot.modelData.kind === "image"
                                        width: 20; height: 20; radius: 10
                                        color: sattyM.containsMouse ? "#33ffffff" : "transparent"
                                        Text { anchors.centerIn: parent; text: "󰏫"; color: vault.cWarm; font.pixelSize: 11; font.family: vault.barFont }
                                        MouseArea { id: sattyM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: vault.annotateImage(slot.modelData) }
                                    }

                                    // Send to phone via KDE Connect (images & files)
                                    Rectangle {
                                        visible: slot.modelData.kind === "image" || slot.modelData.kind === "file"
                                        width: 20; height: 20; radius: 10
                                        color: phoneM.containsMouse ? "#33ffffff" : "transparent"
                                        Text { anchors.centerIn: parent; text: "󰄜"; color: vault.cCool; font.pixelSize: 11; font.family: vault.barFont }
                                        MouseArea { id: phoneM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: vault.sendToPhone(slot.modelData) }
                                    }

                                    // Reveal in Nautilus (files only)
                                    Rectangle {
                                        visible: slot.modelData.kind === "file"
                                        width: 20; height: 20; radius: 10
                                        color: nautM.containsMouse ? "#33ffffff" : "transparent"
                                        Text { anchors.centerIn: parent; text: "󰉋"; color: vault.cText; font.pixelSize: 11; font.family: vault.barFont }
                                        MouseArea { id: nautM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: vault.revealInNautilus(slot.modelData) }
                                    }

                                    // Open URL in browser (URLs only)
                                    Rectangle {
                                        visible: slot.modelData.kind === "url"
                                        width: 20; height: 20; radius: 10
                                        color: openM.containsMouse ? "#33ffffff" : "transparent"
                                        Text { anchors.centerIn: parent; text: "󰖟"; color: vault.cCool; font.pixelSize: 11; font.family: vault.barFont }
                                        MouseArea { id: openM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: vault.openItem(slot.modelData) }
                                    }

                                    // Copy clean URL / Copy path / Copy text
                                    Rectangle {
                                        width: 20; height: 20; radius: 10
                                        color: pathM.containsMouse ? "#33ffffff" : "transparent"
                                        Text {
                                            anchors.centerIn: parent
                                            text: slot.modelData.kind === "url" ? "󰃢" : "󰅍"
                                            color: vault.cSuccess
                                            font.pixelSize: 11
                                            font.family: vault.barFont
                                        }
                                        MouseArea { id: pathM; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: vault.copyPathOrCleanUrl(slot.modelData) }
                                    }
                                }
                            }

                            // Remove button (top-right on hover — orbital re-absorb!)
                            Rectangle {
                                visible: slot.showCardUI
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.margins: 6
                                width: 18; height: 18; radius: 9
                                color: rmMouse.containsMouse ? vault.cDanger : "#cc10121a"
                                border.width: 1
                                border.color: rmMouse.containsMouse ? vault.cDanger : "#44ffffff"
                                z: 5

                                Text {
                                    anchors.centerIn: parent
                                    text: "󰅖"
                                    color: rmMouse.containsMouse ? "#0b0d14" : vault.cText
                                    font.pixelSize: 10
                                    font.family: vault.barFont
                                }

                                MouseArea {
                                    id: rmMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: vault.removeItem(slot.modelData.id, false)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
