// Run with node tools/ios310/test_local.mjs. These are simulated engine responses.
import assert from "node:assert/strict";
import fs from "node:fs";
import vm from "node:vm";
const html = fs.readFileSync(new URL("local.html", import.meta.url), "utf8");
const script = html.match(/<script>([\s\S]*?)<\/script>/)[1];
assert.doesNotMatch(html, /https?:|fetch\(|XMLHttpRequest/);
assert.match(html, /connect-src 'none'/);

function load(state, {online = false, offlineAPI = false, throwOnCatalog = false, throwOnClose = false} = {}) {
    let now = 0;
    const elements = {};
    for (const [, id] of html.matchAll(/ id="(\w+)"/g)) {
        elements[id] = { addEventListener: (type, fn) => { elements[id][type] = fn; } };
    }
    const posts = [], timers = new Map(), callbacks = {};
    const window = {};
    if (!offlineAPI) window.jsBridge = {
        post(name, body) {
            posts.push(name);
            assert.equal(body, "");
            if (name === "CDNI_UseProdServer" && throwOnCatalog) throw Error("unavailable");
            if (name === "closeWebView" && throwOnClose) throw Error("test");
        },
        query(channel, key, callback) {
            assert.equal(channel, "tos");
            assert.equal(typeof callback, "string");
            callbacks[key] = window[callback];
            if (key in state) callbacks[key](JSON.stringify({ value: state[key] }));
        },
    };
    function advance(ms) {
        const end = now + ms;
        let budget = 1000;
        while (timers.size) {
            const [first, at] = [...timers].sort((a, b) => a[1] - b[1])[0];
            if (at > end) break;
            assert.ok(--budget > 0);
            timers.delete(first);
            now = at;
            first();
        }
        now = end;
    }
    vm.runInNewContext(script, {
        document: {getElementById: id => elements[id]},
        window, navigator: {onLine: online},
        setTimeout: (fn, ms) => { timers.set(fn, now + ms); return fn; },
        clearTimeout: fn => timers.delete(fn),
    });
    return {elements, advance, posts, callbacks, timers, window};
}

const initial = {
    CDNIStateEnum: 8, CDNIStateString: "ManifestOk", isPreloginFencePassed: false,
    isCDNIFinished: false, GetDownloadedSizeInBytes: 32, GetTotalSizeToDownload: 64,
};
const complete = {CDNIStateEnum: 24, CDNIStateString: "Idle", isCDNIFinished: true};
for (const online of [false, true]) {
    const state = {...initial};
    const page = load(state, {online});
    assert.equal(page.elements.bar.value, 0.5);
    assert.match(page.elements.status.textContent, /ManifestOk/);
    Object.assign(state, complete);
    page.advance(5000);
    assert.deepEqual(page.posts, ["sysReady", "passPreloginFence"]);
    assert.match(page.elements.status.textContent, /等待/);
    state.isPreloginFencePassed = true;
    page.advance(1000);
    assert.equal(page.elements.title.textContent, "启动就绪");
    page.advance(3199);
    assert.equal(page.posts.length, 2);
    page.advance(1);
    assert.deepEqual(page.posts, ["sysReady", "passPreloginFence", "closeWebView"]);
    page.advance(10000);
    assert.equal(page.timers.size, 0);
    assert.equal(page.elements.check.disabled, false);
}
const catalog = load({CDNIStateEnum: 4});
catalog.advance(4000);
assert.equal(catalog.posts.filter(x => x === "CDNI_UseProdServer").length, 1);
const unavailable = load({CDNIStateEnum: 4}, {throwOnCatalog: true});
assert.equal(unavailable.elements.check.disabled, false);
assert.equal(unavailable.elements.title.textContent, "资源服务暂不可用");

const failed = load({CDNIStateEnum:29});
failed.advance(90000);
assert.equal(failed.elements.title.textContent, "资源安装中断");
assert.deepEqual(failed.posts, ["sysReady"]);
for (const offlineAPI of [true, false]) {
    const silent = load({}, {offlineAPI});
    silent.advance(12000);
    assert.equal(silent.elements.title.textContent, "未收到游戏状态");
    assert.equal(silent.timers.size, 0);
}
const missing = load({...complete});
missing.advance(100000);
assert.deepEqual(missing.posts, ["sysReady"]);
assert.equal(missing.elements.title.textContent, "等待超时");
const stale = missing.callbacks.isPreloginFencePassed;
missing.elements.check.click();
stale(true);
missing.advance(6500);
assert.deepEqual(missing.posts, ["sysReady"]);
const restart = {...complete, isPreloginFencePassed: true};
const interrupted = load(restart);
restart.CDNIStateEnum = 21;
interrupted.advance(6000);
assert.deepEqual(interrupted.posts, ["sysReady"]);
restart.CDNIStateEnum = 24;
interrupted.advance(6000);
assert.deepEqual(interrupted.posts, ["sysReady", "closeWebView"]);
const rejected = load({...complete, isPreloginFencePassed: true}, {throwOnClose: true});
rejected.advance(6000);
assert.equal(rejected.elements.title.textContent, "无法返回游戏");
const stuck = load({...initial,CDNIStateEnum:4,CDNIStateString:"CheckDevNetwork"});
stuck.advance(96000);
assert.equal(stuck.posts.filter(x=>x==="CDNI_UseProdServer").length,3);
assert.equal(stuck.elements.title.textContent,"资源服务未响应");
assert.equal(stuck.elements.check.disabled,false);
assert.equal(stuck.window.wzmInstallStatus()[2],3);
stuck.elements.share.click();
assert.equal(stuck.window.wzmInstallStatus()[6],1);
assert.equal(stuck.window.wzmInstallStatus()[6],0);
stuck.elements.check.click();
assert.equal(stuck.posts.filter(x=>x==="CDNI_UseProdServer").length,4);
const radio = {...initial,CDNIStateEnum:31,GetTotalSizeToDownload:1888000000};
const cell = load(radio);
cell.advance(8000);
assert.match(cell.elements.title.textContent,/Wi-Fi/);
assert.equal(cell.elements.check.disabled,false);
assert.deepEqual(cell.posts,["sysReady","passPreloginFence"]);
radio.CDNIStateEnum=17;
for (let i=1;i<15;i++) {
  radio.GetDownloadedSizeInBytes=i*1048576;
  cell.advance(11000);
}
assert.equal(cell.elements.check.disabled,true);
assert.equal(cell.elements.bar.hidden,false);
Object.assign(radio,complete,{isPreloginFencePassed:true});
cell.advance(6000);
assert.equal(cell.posts.at(-1),"closeWebView");
// Keep listening during a slow finalization, but never close from stage 22.
const finalState = {...initial, CDNIStateEnum:22, CDNIStateString:'ExitInstallStage'};
const finalPage=load(finalState);
finalPage.advance(6000);
assert.equal(finalPage.elements.check.disabled,false);
assert.match(finalPage.elements.title.textContent,/完成资源安装/);
finalPage.advance(100000);
assert.equal(finalPage.posts.filter(x=>x==='passPreloginFence').length,3);
assert.equal(finalPage.posts.includes('closeWebView'),false);
assert.match(finalPage.elements.detail.textContent,/分享日志/);
assert.deepEqual(Array.from(finalPage.window.wzmInstallStatus()).slice(7),[0,0,3]);
finalState.CDNIStateEnum=23;
finalState.isPreloginFencePassed=true;
finalState.isCDNIFinished=true;
finalPage.advance(5000);
assert.equal(finalPage.posts.includes('closeWebView'),false);
Object.assign(finalState,complete);
finalPage.advance(5000);
assert.equal(finalPage.posts.filter(x=>x==='closeWebView').length,1);
const unconfirmed={...initial,CDNIStateEnum:22};
const retry=load(unconfirmed);
retry.advance(7000);
const previous=retry.callbacks.CDNIStateEnum;
retry.elements.check.click();
previous(24);
retry.advance(1500);
assert.equal(retry.window.wzmInstallStatus()[1],22);
assert.equal(retry.window.wzmInstallStatus()[9],1);
assert.equal(retry.posts.includes('closeWebView'),false);
const missingAck={...complete,isPreloginFencePassed:true};
const partial=load(missingAck);
delete missingAck.isPreloginFencePassed;
partial.advance(8500);
assert.equal(partial.posts.includes('closeWebView'),false);
// Cellular optional download states (25/26/27/32) after install must still close the WebView.
for (const optState of [25, 26, 27, 32]) {
    const cellularOpt = {
        CDNIStateEnum: 24, CDNIStateString: "Idle",
        isCDNIFinished: true, isPreloginFencePassed: true,
        GetDownloadedSizeInBytes: 10, GetTotalSizeToDownload: 100,
    };
    const p = load(cellularOpt);
    p.advance(1000);
    cellularOpt.CDNIStateEnum = optState;
    cellularOpt.CDNIStateString = optState === 32 ? "CellularOptionalDownloadChecking" : "OptionalDownloading";
    p.advance(3000);
    assert.equal(p.posts.at(-1), "closeWebView", `state ${optState} must close WebView`);
}
// State 30 is treated as failure when install is NOT finished, and ignored when finished.
const fail30 = load({CDNIStateEnum: 30, isCDNIFinished: false});
fail30.advance(5000);
assert.equal(fail30.elements.title.textContent, "资源安装中断");
// State 31 explicit cellular opt-in: never auto-sent; click posts CDNI_SetAllowCellularDownload and restarts if stopped.
const cellState = {...initial, CDNIStateEnum: 31, GetTotalSizeToDownload: 1888000000};
const cellOpt = load(cellState);
cellOpt.advance(2000);
assert.equal(cellOpt.elements.cellular.hidden, false);
assert.equal(cellOpt.elements.cellular.disabled, false);
assert.equal(cellOpt.posts.includes("CDNI_SetAllowCellularDownload"), false);
cellOpt.elements.cellular.click();
assert.equal(cellOpt.elements.cellular.disabled, true);
assert.equal(cellOpt.posts.filter(x => x === "CDNI_SetAllowCellularDownload").length, 1);
cellOpt.elements.cellular.click(); // duplicate click must not double-post
assert.equal(cellOpt.posts.filter(x => x === "CDNI_SetAllowCellularDownload").length, 1);
// Clicking cellular button after 90s timeout (stopped=true) posts consent once, keeps button disabled while state 31 persists, and restarts polling.
const cellTimeout = {...initial, CDNIStateEnum: 31, GetTotalSizeToDownload: 1888000000};
const cellLate = load(cellTimeout);
cellLate.advance(95000);
assert.equal(cellLate.timers.size, 0);
assert.match(cellLate.elements.detail.textContent, /使用移动数据/);
cellLate.elements.cellular.click();
assert.equal(cellLate.posts.filter(x => x === "CDNI_SetAllowCellularDownload").length, 1);
assert.ok(cellLate.timers.size > 0);
cellLate.advance(2000); // engine still in state 31 for 2 ticks after opt-in
assert.equal(cellLate.elements.cellular.disabled, true);
assert.equal(cellLate.elements.title.textContent, "已允许移动数据");
cellLate.elements.cellular.click(); // must not double-post
assert.equal(cellLate.posts.filter(x => x === "CDNI_SetAllowCellularDownload").length, 1);
Object.assign(cellTimeout, complete, {isPreloginFencePassed: true});
cellLate.advance(5000);
assert.equal(cellLate.posts.at(-1), "closeWebView");
// Force-enter button is immediately enabled, posts passPreloginFence + closeWebView, deduplicates while closing, and recovers after 5s.
const forceStuckState = {...initial, CDNIStateEnum: 22, CDNIStateString: "ExitInstallStage"};
const forcePage = load(forceStuckState);
assert.equal(forcePage.elements.force.disabled, false);
assert.equal(forcePage.window.wzmForceAck(), 0);
assert.equal(forcePage.window.wzmInstallStatus().length, 10);
forcePage.elements.force.click();
assert.equal(forcePage.elements.force.disabled, true);
assert.equal(forcePage.elements.check.disabled, true);
assert.equal(forcePage.elements.title.textContent, "正在强制进入");
assert.equal(forcePage.window.wzmForceAck(), 1);
assert.equal(forcePage.window.wzmForceAck(), 0);
assert.equal(forcePage.posts.filter(x => x === "passPreloginFence").length, 1);
assert.equal(forcePage.posts.filter(x => x === "closeWebView").length, 1);
forcePage.elements.force.click(); // duplicate click while force-closing must not double-post
assert.equal(forcePage.posts.filter(x => x === "closeWebView").length, 1);
forcePage.advance(5000); // still shown after 5s -> re-enables both buttons
assert.equal(forcePage.elements.title.textContent, "启动页仍在显示");
assert.equal(forcePage.elements.force.disabled, false);
assert.equal(forcePage.elements.check.disabled, false);
forcePage.elements.force.click(); // second explicit attempt works
assert.equal(forcePage.posts.filter(x => x === "closeWebView").length, 2);
// Force-enter works during the 3.2s ready countdown (cancels timer, posts closeWebView once).
const forceReady = load({...complete, isPreloginFencePassed: true});
assert.equal(forceReady.elements.title.textContent, "启动就绪");
forceReady.elements.force.click();
assert.equal(forceReady.posts.filter(x => x === "closeWebView").length, 1);
forceReady.advance(4000);
assert.equal(forceReady.posts.filter(x => x === "closeWebView").length, 1);
// Force-enter works after 90s timeout (stopped=true) and after install failure (state 29).
const forceFailed = load({CDNIStateEnum: 29, isCDNIFinished: false});
assert.equal(forceFailed.elements.title.textContent, "资源安装中断");
forceFailed.elements.force.click();
assert.equal(forceFailed.posts.includes("passPreloginFence"), true);
assert.equal(forceFailed.posts.at(-1), "closeWebView");
// Force-enter handles missing jsBridge and throwing closeWebView cleanly.
const forceOffline = load({}, {offlineAPI: true});
forceOffline.elements.force.click();
assert.equal(forceOffline.elements.title.textContent, "无法强制进入");
assert.equal(forceOffline.elements.force.disabled, false);
assert.equal(forceOffline.elements.check.disabled, false);
const forceThrow = load({CDNIStateEnum: 4}, {throwOnClose: true});
forceThrow.elements.force.click();
assert.equal(forceThrow.elements.title.textContent, "无法返回游戏");
assert.equal(forceThrow.elements.force.disabled, false);
assert.equal(forceThrow.elements.check.disabled, false);
forceThrow.elements.check.click();
assert.equal(forceThrow.elements.force.disabled, false);
// Clicking cellular while force-closing in state 31 is ignored; after 5s timeout cellular works again.
const forceCell = load({...initial, CDNIStateEnum: 31, GetTotalSizeToDownload: 1888000000});
forceCell.advance(1000);
forceCell.elements.force.click();
forceCell.elements.cellular.click();
assert.equal(forceCell.posts.includes("CDNI_SetAllowCellularDownload"), false);
forceCell.advance(5000);
forceCell.elements.cellular.click();
assert.equal(forceCell.posts.filter(x => x === "CDNI_SetAllowCellularDownload").length, 1);
console.log("Local bridge tests passed");
