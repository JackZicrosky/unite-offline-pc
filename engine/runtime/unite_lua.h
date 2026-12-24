// UNITE: our own additions to the game's screens, written in Lua like the screens themselves. When the game loads one of the
// screens named in unite_hooks.cpp, it gets a chunk that runs the original (carried inside as a string) and then our script
// with its result. Nothing of the game's own scripts is in here.
#pragma once
static const char k_lua_lobby[] = R"LUA(
-- UNITE: "Mark all as read", a pill under the lobby's "UNITE Club membership" one, on the right stick's click (R3).
-- Runs once, right after the game's own lobby script; P is that screen's class.
local P = ...
local EVERY = 1000000                                        -- the red dot number that means "all of them" to our server
local Prefs, Keys = CS.PlayerPrefsExtension.M.PlayerPrefsEx, CS.SwitchModule.M.SwitchKeyCodeAction
local Dots, Mgr = require('M/Lobby/RedDot/DataPool/lua_RedDotDataPool'), require('M/Lobby/RedDot/lua_RedDotMgr')
local Act, Shop = require('M/Lobby/Activity/lua_ActivityUtil'), require('M/Lobby/Shop/DataPool/lua_ShopDataPool')
local RedUtil, UIUtil = require('M/Lobby/RedDot/lua_RedDotUtil'), require('M/Lobby/UI/lua_LuaUIUtil')

-- What was read: d<red dot> = the number on it, e<event> and s<shop> = 1. A dot comes back when its number grows past that,
-- or when it went away by itself (reward taken) and something new lights it. Kept in the game's own preferences.
local read, owner
local function load_read()
    local who = 'unite_read_' .. tostring(MLuaDataOceanMgr.Instance.RedDotDataPool:GetUniqUserName())
    if who == owner then return end
    owner, read = who, {}
    for k, v in Prefs.GetString(who, ''):gmatch('(%a%d+)=(%d+)') do read[k] = tonumber(v) end
end
local function save_read()
    local t = {}; for k, v in pairs(read) do t[#t + 1] = k .. '=' .. v end
    table.sort(t); Prefs.SetString(owner, table.concat(t, ',')); Prefs.Save()
end
local function set(k, v) if read[k] ~= v then read[k] = v; save_read() end end
local function unread(id, num)                               -- the number to show for a red dot: 0 while it is read
    load_read(); local r = read['d' .. id]
    if not r then return num end
    if num > r then set('d' .. id, nil); return num end
    if num > 0 then set('d' .. id, num) end
    return 0
end

-- every red dot the server or the game raises passes here
local replace, clear, update, clear_state = Dots.ReplaceRedDotNum, Dots.ClearRedDot, Mgr.UpdateRedDotState, Mgr.ClearRedDotState
local seen = {}                                              -- dots cleared because their screen was opened: they stay read
Dots.ReplaceRedDotNum = function(self, id, num) if unread(id, num) > 0 then replace(self, id, num) else clear(self, id) end end
Mgr.UpdateRedDotState = function(self, id, num) if unread(id, num) > 0 then update(self, id, num) else clear_state(self, id) end end
Dots.ClearRedDot = function(self, id) load_read(); if not seen[id] then set('d' .. id, nil) end; return clear(self, id) end
local ask = Mgr.OnCSRedDotClearReq
Mgr.OnCSRedDotClearReq = function(self, id, ...) seen[id] = true; return ask(self, id, ...) end
local info = Dots.OnSCRedDotInfoNtf
local function filter(pool)
    load_read(); local list, gone = pool:GetRedDotList(), {}
    for i = #list, 1, -1 do if unread(list[i].RedDotID, list[i].RedDotBadgeNum) == 0 then gone[#gone + 1] = table.remove(list, i).RedDotID end end
    return gone
end
Dots.OnSCRedDotInfoNtf = function(self, ...) info(self, ...); filter(self) end

-- the dots of single events and of the shop's pages are worked out by the game itself
local event_dot = Act.GetRedDotStatus
Act.GetRedDotStatus = function(data)
    local on = event_dot(data)
    if data == nil then return on end
    load_read(); local k = 'e' .. data:GetSrcData().ActivityID
    if read[k] and not on then set(k, nil) end
    return on and not read[k]
end
local new_sales = Shop.HandleNewSaleInfo
local function read_shops(pool) for id, s in pairs(pool.newSaleInfoList or {}) do if read['s' .. id] then s.newTag = false end end end
Shop.HandleNewSaleInfo = function(self, ...) new_sales(self, ...); load_read(); read_shops(self) end

-- "NEW" markers on Pokemon, holowear, outfits, items, medals...: our server clears its own, this clears the game's copy
local TAG, LIST = { NewTag = 1, newTag = 1, IsNewTag = 1, IsNewUnLock = 1, IsNewBadge = 1 }, { AvatarNewTagInfo = 1, mPositiveItemNewTags = 1 }
local SKIP = { LuaBinDataPool = 1, mTableDataPool = 1, __map_datatables = 1, RedDotDataPool = 1 }
local function wipe(t, been, depth)
    if been[t] or depth > 9 then return end
    been[t] = true
    for k, v in pairs(t) do
        if type(v) == 'table' then
            if LIST[k] then for q in pairs(v) do v[q] = nil end elseif not SKIP[k] then wipe(v, been, depth + 1) end
        elseif TAG[k] then
            if v == 1 then t[k] = 0 elseif v == true then t[k] = false end
        end
    end
end

local function mark_all(page)
    load_read()
    local ocean, lobby = MLuaDataOceanMgr.Instance, MLuaLobbyMgr.Instance
    local pkg = LuaProtocol.pbCSPkg()
    pkg.PkgHead.MsgID = 122201; pkg.PkgData.CSRedDotClearReq.RedDotID = EVERY; MLuaNetMgr.SendNetMsg(pkg)
    for id in pairs(ocean.ActivityDataPool:GetAllActivityDataDict()) do read['e' .. id] = 1; Act.SetActivityClientRedDotVisible(id, false) end
    for id, s in pairs(ocean.ShopDataPool.newSaleInfoList or {}) do if s.newTag then read['s' .. id] = 1 end end
    read_shops(ocean.ShopDataPool)
    local list = {}
    for _, d in ipairs(ocean.RedDotDataPool:GetRedDotList()) do list[#list + 1] = d.RedDotID; read['d' .. d.RedDotID] = d.RedDotBadgeNum end
    save_read()
    for _, id in ipairs(list) do clear(ocean.RedDotDataPool, id); clear_state(lobby.mRedDotMgr, id) end
    wipe(ocean, {}, 0)
    for _, tip in pairs(lobby.mGameLobbyTipsMgr:GetServerTipsData()) do
        if tip.BubTipBadgeNum > 0 then page:ReqClearBubTips(tip.BubTipID); lobby.mGameLobbyTipsMgr:HideBottomTips(tip.BubTipID) end
    end
    UIUtil.ShowStrTip('All notifications marked as read')
end

-- the pill: a copy of the membership one with its own words, icon and button
local function sprite(name)
    local all = CS.UnityEngine.Resources.FindObjectsOfTypeAll(typeof(CS.UnityEngine.Sprite))
    for i = 0, all.Length - 1 do if all[i].name == name then return all[i] end end
end
local pressed                                                -- when; it acts a moment later, unless L3 joined in and opened the settings menu
local function add_pill(page)
    local from = page.transform:Find('Panel/LeftTop/Privilege')
    if from == nil or from.parent:Find('MarkAllRead') ~= nil then return end
    local go = CS.UnityEngine.Object.Instantiate(from.gameObject, from.parent)
    go.name = 'MarkAllRead'
    local t = go.transform
    t:SetSiblingIndex(from:GetSiblingIndex())
    t.anchoredPosition = CS.UnityEngine.Vector2(from.anchoredPosition.x, from.anchoredPosition.y - 46)
    t:Find('on').gameObject:SetActive(false); t:Find('off').gameObject:SetActive(true)
    t:Find('off/Image/off'):GetComponent(typeof(CS.UnityEngine.UI.Text)).text = 'Mark all as read'
    local icon = t:Find('off/icon'):GetComponent(typeof(CS.UnityEngine.UI.Image)); local s = sprite('t_common_icon_mail')
    if s then icon.sprite = s; icon.transform.sizeDelta = CS.UnityEngine.Vector2(40, 32) end
    local key = t:Find('off/Image/GameObject (1)/pref_GlobalKey_ZR')
    key.name = 'pref_GlobalKey_R3'
    s = sprite('t_common_image_PressedR'); if s then key:GetComponent(typeof(CS.UnityEngine.UI.Image)).sprite = s end
    local input = key:GetComponent(typeof(Keys)).keyActionData[0].inputKeyList
    input:Clear(); input:Add(Keys.SwitchInput.RightStickButton)
    local button = go:GetComponent(typeof(CS.UnityEngine.UI.Button))
    button.onClick:RemoveAllListeners()
    button.onClick:AddListener(function() pressed = CS.UnityEngine.Time.unscaledTime end)
end
local update_page = P.OnUpdatePage
P.OnUpdatePage = function(self, dt)
    if update_page then update_page(self, dt) end
    if pressed and CS.UnityEngine.Time.unscaledTime - pressed > 0.25 then
        pressed = nil
        if not load('', '=unite?')() then mark_all(self) end
    end
end
local open = P.OnOpenPage
P.OnOpenPage = function(self, ...)
    open(self, ...)
    local ok, e = pcall(add_pill, self); if not ok then load('pill: ' .. tostring(e), '=unite!') end
end
for _, id in ipairs(filter(MLuaDataOceanMgr.Instance.RedDotDataPool)) do   -- the server's first list came before this script
    clear_state(MLuaLobbyMgr.Instance.mRedDotMgr, id)
end
)LUA";
// tests only (UN_LUA_DEV=<file>): runs that file with the open lobby whenever it changes
static const char k_lua_dev[] = R"LUA(
local P = ...
local update, n = P.OnUpdatePage, 0
P.OnUpdatePage = function(self, dt)
    if update then update(self, dt) end
    n = n + 1
    if n % 15 == 0 then
        local f, e = load('--', '=unite'); local ok = f
        if f then ok, e = pcall(f, self) end
        if not ok then load('dev: ' .. tostring(e), '=unite!') end
    end
end
)LUA";
