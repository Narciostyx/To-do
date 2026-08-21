/* app.js — 公共桥与工具函数（compact/detail 页面共用）
 *
 * 桥协议见 ARCHITECTURE.md 第 9 节：
 *   JS → C++ : window.chrome.webview.postMessage({type:..., ...})
 *   C++ → JS : window.chrome.webview.addEventListener('message', ...)
 * 时间约定：due_at / created_at 为 Unix 秒（UTC），前端本地化显示。
 */
"use strict";

const bridge = window.chrome.webview;

/** 向 C++ 发消息（自动 JSON 序列化） */
function send(msg) {
    if (bridge) bridge.postMessage(msg);
}

/** 注册 C++ 消息处理（已解析为对象） */
function onMsg(handler) {
    if (bridge) {
        // WebView2 的 PostWebMessageAsJson 推送到前端时，
        // e.data 已是解析后的 JS 对象，不能再 JSON.parse
        bridge.addEventListener("message", (e) => handler(e.data));
    }
}

/** Unix 秒 → datetime-local 输入框值（本地时间） */
function secondsToLocalInput(sec) {
    if (!sec) return "";
    const d = new Date(sec * 1000);
    const pad = (n) => String(n).padStart(2, "0");
    return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}T${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

/** datetime-local 输入框值 → Unix 秒（本地时间；空值返回 0） */
function localInputToSeconds(str) {
    if (!str) return 0;
    const ms = new Date(str).getTime();
    return Number.isFinite(ms) ? Math.round(ms / 1000) : 0;
}

/** 综合优先级 → 显示文本（保留 1 位小数，整数不带小数点） */
function fmtPriority(p) {
    if (typeof p !== "number") return "0";
    return Math.abs(p - Math.round(p)) < 1e-9 ? String(Math.round(p)) : p.toFixed(1);
}

/** Unix 秒 → 列表显示的截止日期文本（本地时间，如 "08-04 21:30"；无截止返回空） */
function fmtDue(sec) {
    if (!sec) return "";
    const d = new Date(sec * 1000);
    const pad = (n) => String(n).padStart(2, "0");
    return `${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

/** 每日任务的提醒时刻文本（如 "每日 09:00 / 15:00 / 21:00"） */
function fmtDaily(times) {
    if (!times || !times.length) return "每日";
    return "每日 " + times.join(" / ");
}

/** 渲染单个列表项（compact/detail 共用） */
function itemHTML(item) {
    const overdue = item.overdue ? " overdue" : "";
    const done = item.completed ? " done" : "";
    const daily = item.repeat_type === "daily";
    const name = item.title || "(无标题)";
    // 名称做 HTML 转义，防止内容注入
    const esc = name.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    // 每日类型：显示每日时刻徽标；一次性：显示截止日期
    const dueText = daily ? fmtDaily(item.repeat_times) : fmtDue(item.due_at);
    const badge = daily ? '<span class="badge">每日</span>' : "";
    return `<li class="item${overdue}${done}${daily ? " daily" : ""}" data-id="${item.id}">
        <span class="done-btn" title="标记完成"></span>
        <span class="name">${esc}</span>
        ${badge}
        <span class="due">${dueText}</span>
    </li>`;
}

/** 渲染列表到容器；空数据显示占位 */
function renderList(el, items, emptyText) {
    el.innerHTML = "";
    if (!items || items.length === 0) {
        const li = document.createElement("li");
        li.className = "empty";
        li.textContent = emptyText || "暂无事项";
        el.appendChild(li);
        return;
    }
    // 后端已按综合优先级排好序，直接按序渲染
    items.forEach((it) => {
        const div = document.createElement("div");
        div.innerHTML = itemHTML(it).trim();
        el.appendChild(div.firstChild);
    });
}

/* ---------- 自定义标题栏（无边框窗口） ---------- */
/**
 * 绑定标题栏：拖动窗口 + 按钮（最小化/最大化/关闭）+ 双击最大化。
 * 说明：WebView2 对 -webkit-app-region: drag 支持不完整，拖动用 JS
 * 增量位移方案（mousedown 记录起点 → mousemove 发 moveBy → C++ SetWindowPos）。
 */
function setupTitlebar(root) {
    const bar = root.querySelector(".titlebar");
    if (!bar) return;

    // 按钮：最小化/最大化/关闭
    bar.querySelectorAll(".tb-btn").forEach((btn) => {
        btn.addEventListener("click", () => {
            send({ type: "windowControl", action: btn.dataset.act });
        });
    });

    // ---- 拖动窗口（JS 增量位移 + rAF 节流） ----
    let dragState = null;   // 非空 = 正在按住标题栏
    let rafId = 0;
    let pendingMove = null;

    function flushMove() {
        rafId = 0;
        if (pendingMove) {
            send({ type: "windowControl", action: "moveBy", dx: pendingMove.dx, dy: pendingMove.dy });
            pendingMove = null;
        }
    }

    bar.addEventListener("mousedown", (e) => {
        if (e.target.closest(".tb-btn")) return;   // 按钮区域不拖动
        dragState = { x: e.screenX, y: e.screenY };
        e.preventDefault();
    });
    window.addEventListener("mousemove", (e) => {
        if (!dragState) return;
        const dx = e.screenX - dragState.x;
        const dy = e.screenY - dragState.y;
        if (dx || dy) {
            dragState.x = e.screenX;
            dragState.y = e.screenY;
            pendingMove = { dx, dy };
            if (!rafId) rafId = requestAnimationFrame(flushMove);
        }
    });
    window.addEventListener("mouseup", () => {
        dragState = null;
    });

    // 双击标题栏空白区 → 最大化/还原
    bar.addEventListener("dblclick", (e) => {
        if (!e.target.closest(".tb-btn")) {
            send({ type: "windowControl", action: "maximize" });
        }
    });
}

/* 页面就绪后通知 C++（触发 init 流程，C++ 会推回 view + items） */
document.addEventListener("DOMContentLoaded", () => {
    setupTitlebar(document);
    send({ type: "init" });
});
