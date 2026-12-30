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
// more for the same screen: the Gallery, a missing text, longer cups. UN (package.loaded.unite) is shared with the hook below.
static const char k_lua_more[] = R"LUA(
local P = ...
local UN = {}; package.loaded.unite = UN
-- The Gallery button: the official web comic, in a page of the game (this version has no web browser). The chapter cards are
-- the News page with other contents; the comic itself comes from the server's /gallery folder.
local E = CS.UnityEngine
local WEB, UIM = 'http://image.pokemon-unitepgame.com/gallery/', require('M/UI/lua_UIMgr')
local PAGE = 'pref_ActivityNoticePage'
local G, jobs                                                -- the open gallery; pictures on their way

local function log(e) load('gallery: ' .. tostring(e), '=unite!') end
local function get(path, done)
    local r = E.Networking.UnityWebRequest.Get(WEB .. path); r:SendWebRequest(); jobs[#jobs + 1] = { r = r, done = done }
end
local function picture(path, done, second)                   -- some languages lack a page: then the English one
    get('ossweb-img/' .. G.lang .. '/' .. path, function(r)
        if r.responseCode ~= 200 then
            if second or G.lang == 'en' then G.busy = false; return log('no ' .. path) end
            local was = G.lang; G.lang = 'en'; picture(path, done, true); G.lang = was; return
        end
        local t = E.Texture2D(2, 2, E.TextureFormat.RGB24, false); E.ImageConversion.LoadImage(t, r.downloadHandler.data, true)
        t.wrapMode = E.TextureWrapMode.Clamp; done(t)
    end)
end
local function run_jobs()
    if not jobs then return end
    for i = #jobs, 1, -1 do
        local j = jobs[i]
        if j.r.isDone then table.remove(jobs, i); local ok, e = pcall(j.done, j.r); j.r:Dispose(); if not ok then log(e) end end
    end
end
local function box(name, parent, x, y, w, h)
    local go = E.GameObject(name, typeof(E.RectTransform)); local t = go.transform; t:SetParent(parent, false)
    local mid = E.Vector2(0.5, 0.5); t.anchorMin, t.anchorMax, t.pivot = mid, mid, mid
    t.anchoredPosition, t.sizeDelta = E.Vector2(x, y), E.Vector2(w, h); go.layer = parent.gameObject.layer
    return go
end

-- the reader: two pages next to each other, right to left like the comic says
local PAGES, H = 4, 684
local function key(from, sprite_name, input, x, act)         -- a controller button's picture that also works as that button
    local go = E.Object.Instantiate(from.gameObject, G.reader.transform); go.name = 'key'
    local t = go.transform; local mid = E.Vector2(0.5, 0.5); t.anchorMin, t.anchorMax = mid, mid; t.anchoredPosition = E.Vector2(x, 0)
    local all = E.Resources.FindObjectsOfTypeAll(typeof(E.Sprite))
    for i = 0, all.Length - 1 do if all[i].name == sprite_name then go:GetComponent(typeof(E.UI.Image)).sprite = all[i]; break end end
    local b = go:GetComponent(typeof(E.UI.Button)) or go:AddComponent(typeof(CS.UIModule.M.PMButton))
    b.onClick:RemoveAllListeners(); b.onClick:AddListener(act)
    local d = go:GetComponent(typeof(CS.SwitchModule.M.SwitchKeyCodeAction)).keyActionData[0]
    d.inputKeyList:Clear(); d.inputKeyList:Add(input); d.actionList[0].actionObj = b
end
local show
local function turn(by)
    if not G or not G.reader or G.busy then return end
    local n = (G.chapter - 1) * PAGES + G.at + by
    if n < 0 or n >= #G.names * PAGES then return end
    show(n // PAGES + 1, n % PAGES)
end
local function close_reader()
    for _, t in pairs(G.tex) do E.Object.Destroy(t) end
    G.tex = {}; E.Object.Destroy(G.reader); G.reader = nil
end
show = function(chapter, at)
    if not G.reader then
        G.reader, G.tex = box('Reader', G.page.transform, 0, 16, 1700, 690), {}
        G.reader:AddComponent(typeof(E.UI.Image)).color = E.Color(0.06, 0.06, 0.09, 1)
        G.raw = {}
        for i = 1, 2 do G.raw[i] = box('Page' .. i, G.reader.transform, 0, 0, 1, H):AddComponent(typeof(E.UI.RawImage)); G.raw[i].raycastTarget = false; G.raw[i].enabled = false end
        local title = G.page.transform:Find('Panel/ItemContent/TitleRoot/TitleTxt')
        local t = E.Object.Instantiate(title.gameObject, G.reader.transform); G.where = t:GetComponent(typeof(E.UI.Text))
        local tt = t.transform; local mid = E.Vector2(0.5, 0.5); tt.anchorMin, tt.anchorMax, tt.pivot = mid, mid, mid
        tt.anchoredPosition, tt.sizeDelta = E.Vector2(-575, 300), E.Vector2(130, 60); G.where.fontSize = 20; G.where.alignment = E.TextAnchor.MiddleCenter
        local I, from = CS.SwitchModule.M.SwitchKeyCodeAction.SwitchInput, G.lobby.transform:Find('Panel/LeftTop/Privilege/off/Image/GameObject (1)/pref_GlobalKey_ZR')
        key(from, 't_common_image_L', I.ButtonL, 575, function() turn(-2) end)
        key(from, 't_common_image_R', I.ButtonR, -575, function() turn(2) end)
    end
    G.busy = true; local got, g = {}, G
    local function ready(i, t)
        if G ~= g or not G.reader then return E.Object.Destroy(t) end
        got[i] = t; if not (got[1] and got[2]) then return end
        for j = 1, 2 do
            if G.tex[j] then E.Object.Destroy(G.tex[j]) end
            G.tex[j] = got[j]; local w = H * got[j].width / got[j].height
            G.raw[j].texture = got[j]; G.raw[j].enabled = true
            G.raw[j].transform.sizeDelta = E.Vector2(w, H); G.raw[j].transform.anchoredPosition = E.Vector2((j == 1 and 1 or -1) * (w / 2 + 1), 0)
        end
        G.chapter, G.at, G.busy = chapter, at, false
        G.where.text = G.names[chapter] .. '\n' .. (at + 1) .. '-' .. (at + 2) .. ' / ' .. PAGES
    end
    for i = 1, 2 do picture(chapter .. '/' .. (at + i - 1) .. '.jpg', function(t) ready(i, t) end) end
end

-- the page with the chapters
local function close_gallery()
    local g = G; G = nil; if not g then return end
    for _, t in pairs(g.covers) do E.Object.Destroy(t) end
    if g.title then g.title.text = g.old_title end
    if g.icon then g.icon:SetActive(true) end
    for t, at in pairs(g.moved) do if not t:Equals(nil) then t.anchoredPosition = at end end
end
local function fill()
    local page = G.page; local list = {}
    for i, name in ipairs(G.names) do
        list[i] = { IconPath = '', ItemNameUp = '', ItemNameDown = name, Title = '', ActivityNotifyDetail = '', NoticeTagType = 0, OperateType = 0, OperateParam = '' }
    end
    page.activityNoticeTable = list
    page.itemList.OnUpdateItemForLua = function(index, item)
        local i, g = index + 1, G; if not g then return end
        item:SetData(page, list[i])
        for _, t in ipairs { item.mRecommend, item.mNewest, item.mPreview } do t.gameObject:SetActive(false) end
        local name = item.mNameDownTxt.transform             -- the chapter's name at the foot of its card
        if not g.moved[name] then g.moved[name] = name.anchoredPosition; name.anchoredPosition = E.Vector2(name.anchoredPosition.x, name.anchoredPosition.y - 128) end
        item.mClickBtn.onClick:RemoveAllListeners()
        item.mClickBtn.onClick:AddListener(function() if G.reader then turn(2) else show(i, 0) end end)
        local function cover(t)
            local w, h = t.width, t.height; local side = math.min(w, h * 336 / 378)
            item.mIcon.sprite = E.Sprite.Create(t, E.Rect((w - side) / 2, 0, side, h), E.Vector2(0.5, 0.5))
        end
        if g.covers[i] then cover(g.covers[i]) else
            picture('pic' .. (i - 1) .. '.jpg', function(t) if G ~= g then return E.Object.Destroy(t) end; g.covers[i] = t; cover(t) end)
        end
    end
    page:RefreshContent()
end
local function open_gallery()
    local lobby = UN.lobby; if not lobby or G then return end
    local code = MLuaDataOceanMgr.Instance.LuaBinDataPool:GetDataTable('pbLanguages_Change'):GetDataByKey(MLuaDataOceanMgr.Instance.SettingsDataPool:GetLanguageType()).ShortCodes:lower()
    jobs = {}
    UIM.Instance:OpenOutSidePage(PAGE, { activityNoticeTable = {} })
    local page = UIM.Instance:GetPage(PAGE); if not page then return log('no page') end
    G = { page = page, lobby = lobby, lang = code == 'zh-tw' and code or code:sub(1, 2), names = { '1', '2', '3', '4' }, covers = {}, tex = {}, moved = {} }
    local root = page.transform:Find('Panel/ItemContent/TitleRoot')
    G.title = root:Find('TitleTxt'):GetComponent(typeof(E.UI.Text)); G.old_title = G.title.text; G.title.text = 'Gallery'
    G.icon = root:Find('icon').gameObject; G.icon:SetActive(false)
    page.mCloseBtn.onClick:RemoveAllListeners()
    page.mCloseBtn.onClick:AddListener(function()
        if G and G.reader then return close_reader() end
        close_gallery(); page:ClosePage()
    end)
    get('js/i18n.js', function(r)                            -- the comic's own words for "Chapter 1" and its title
        for part in (r.downloadHandler.text .. "id:'"):gmatch("(.-)id:'") do
            if part:match("^[%w-]+") == G.lang then
                local names, title = {}, part:match("title:(%b'')") or part:match('title:(%b"")')
                for n in (part:match('homect:(%b[])') or ''):gmatch("'(.-)'") do names[#names + 1] = n end
                if #names == 4 then G.names = names end
                if title then G.title.text = title:sub(2, -2) end
            end
        end
        fill()
    end)
end
UN.gallery = open_gallery

-- Battle Pass > Missions: the game's texts lack the one for this button, and the button above it cuts off its last word
local fitted, count = nil, 0
UN.tick = function()
    run_jobs()
    if G and not UIM.Instance:GetPage(PAGE) then close_gallery() end
    count = count + 1; if count % 5 > 0 then return end
    local pass = UIM.Instance:GetPage('pref_BattlePassPage')
    if pass ~= fitted then
        fitted = pass
        local t = pass and pass.transform:Find('Panel/pref_BattlePassTaskWidget/Root/pref_BattlePassExpItemWidget/BtnLevelBought/all/Text')
        if t then t:GetComponent(typeof(E.UI.Text)).resizeTextForBestFit = true end
    end
    local page = UIM.Instance:GetPage('pref_ActivityPage'); if page then UN.event_page(page) end
end
-- old event pages whose pictures no longer fit this version of the game
UN.event_page = function(page)
    local name = page.mCurrContentWidgetName
    if name == 'pref_ActivityTheLoginBoxWidget' then             -- its box pictures left the game: white squares
        local w = page.transform:Find('Panel/Root/Content/' .. name .. '(Clone)'); if not w then return end
        local a = w:GetComponentsInChildren(typeof(E.UI.Image), true)
        for i = 0, a.Length - 1 do
            local x = a[i]; if (x.sprite == nil or x.sprite:Equals(nil)) and x.enabled then x.enabled = false end
        end
    elseif name == 'pref_ActivityCampWidget' or name == 'pref_ActivityCampTaskWidget' then                -- Team Clash: likewise; its panels get plain colours, so that their texts stay readable
        local w = page.transform:Find('Panel/Root/Content/' .. name .. '(Clone)'); if not w then return end
        local all = w:GetComponentsInChildren(typeof(E.Transform), true)        -- two shapes whose pictures are gone hide the stadium behind a white sheet
        for i = 0, all.Length - 1 do local n = all[i].name; if n:find('^bg_red') or n:find('^bg_blue') then all[i].gameObject:SetActive(false) end end
        if name ~= 'pref_ActivityCampWidget' then
            for path, colour in pairs { ['BG/blue'] = false, ['BG/red'] = false, ['campName/bgBlue'] = E.Color(0.1, 0.35, 0.9, 0.9), ['campName/bgRed'] = E.Color(0.85, 0.15, 0.15, 0.9) } do
                local t = w:Find(path); local x = t and t:GetComponent(typeof(E.UI.Image))
                if x and (x.sprite == nil or x.sprite:Equals(nil)) then if colour then x.color = colour else x.enabled = false end end
            end
            return
        end
        local a = w:GetComponentsInChildren(typeof(E.UI.Image), true)
        for i = 0, a.Length - 1 do
            local x = a[i]
            if (x.sprite == nil or x.sprite:Equals(nil)) and x.enabled then
                local n, wide, up = x.name, x.rectTransform.rect.width, ''; local t = x.transform.parent
                for _ = 1, 3 do if t then up = up .. t.name .. '/'; t = t.parent end end
                local red = n:find('^red') or up:find('^red/') or up:find('RedBtn') or n == 'R'
                if n == 'BG' or n:lower():find('mask') or n:find('^Image') then                -- the background is still on its way
                elseif n:find('^line') then x.enabled = wide < 200
                elseif n == 'Tips' or n == 'maCampBg' then x.color = E.Color(1, 1, 1, 0.85)
                elseif wide < 150 then x.enabled = false
                elseif red then x.color = E.Color(0.85, 0.15, 0.15, 0.9)
                elseif n == 'L' or n:find('^blue') or up:find('^blue/') or up:find('BlueBtn') then x.color = E.Color(0.1, 0.35, 0.9, 0.9)
                else x.color = E.Color(0, 0, 0, 0.45) end
            end
        end
    elseif name == 'pref_ActivityWesternCowboyWidget' then       -- Cramorant's Daily Walk: the prairie behind it is gone, also from the official picture server
        local w = page.transform:Find('Panel/Root/Content/' .. name .. '(Clone)'); if not w then return end
        for _, ty in ipairs { E.UI.Image, E.UI.RawImage } do
            local a = w:GetComponentsInChildren(typeof(ty), true)
            for i = 0, a.Length - 1 do
                local x = a[i]; local p = ty == E.UI.Image and x.sprite; if ty == E.UI.RawImage then p = x.texture end
                if (p == nil or p:Equals(nil)) and x.enabled and not x.name:lower():find('mask') then
                    if x.rectTransform.rect.width > 700 then x.color = E.Color(0.93, 0.78, 0.55, 1) else x.enabled = false end
                end
            end
        end
    elseif name == 'pref_ActivityAssembleGiftWidget' then        -- Zacian's Weald: the marker's frame and the die's picture are gone; the die is still there as an item
        local w = page.transform:Find('Panel/Root/Content/' .. name .. '(Clone)/AdventurePanel'); if not w then return end
        local a = w:GetComponentsInChildren(typeof(E.UI.Image), true)
        for i = 0, a.Length - 1 do
            local x = a[i]
            if (x.sprite == nil or x.sprite:Equals(nil)) and x.enabled and x.color.a > 0 and not x.name:lower():find('mask') then
                if not x.name:find('dice$') then x.enabled = false
                elseif UN.die ~= w then
                    UN.die = w; local item = require('M/Lobby/Common/lua_ItemUtil'):GetItemBaseCfg(1002009004)
                    require('M/Common/lua_MLuaCdnUtil').SetDynamicSprite(x, item.ItemIcon, item.DynamicType)
                end
            end
        end
    elseif name == 'pref_ActivityPkmLapsNewWidget' then          -- dice boards: 2023's art is a cut-out, not a full screen
        local t = page.transform:Find('Panel/Root/Content/' .. name .. '(Clone)/PokemonIcon'); if not t then return end
        local x = t:GetComponent(typeof(E.UI.RawImage)) or t:GetComponent(typeof(E.UI.Image)); if not x or x:Equals(nil) then return end
        local p = x.mainTexture; if not p or p.width < 64 or p.width >= 1600 then return end
        local r = x.rectTransform; if math.abs(r.rect.width - p.width) < 1 then return end
        local mid = E.Vector2(0.5, 0.5); r.anchorMin, r.anchorMax, r.pivot = mid, mid, E.Vector2(-2.4, 0.5)   -- the opening animation holds the position, so the pivot moves it to the empty right side
        r.sizeDelta = E.Vector2(p.width, p.height); r.localScale = E.Vector3(0.8, 0.8, 1);
        log('dice board art ' .. p.width .. 'x' .. p.height)
    end
end
UN.words = function()                                        -- on every visit to the lobby: another language brings its own texts
    local texts = MLuaDataOceanMgr.Instance.LanguageMapPool:GetLanguageMapDic(); local have, all = texts:TryGetValue('BattlePass_ButtonGetReward')
    if have then texts:set_Item('System_BattlePass_Reward_Btn_17783_001', all) end
    local _, shop = texts:TryGetValue('Operation_System_Shop_0')        -- November 2022's shop link
    local rows = MLuaDataOceanMgr.Instance.LuaBinDataPool:GetDataTable('pbActivity_Base')      -- events without a name of their own get the one of their later run, or of their group
    for _, id in ipairs { 952, 958 } do local row = shop and rows and rows:GetDataByKey(id); if row then row.ActivityBGTitle = shop end end
    for key, id in pairs { OpsEvent_Event_Title_17064_001 = 17211, OpsEvent_Event_Title_17086_001 = 17211, OpsEvents_Event_Tab_21105_001 = 16301, OpsEvents_Event_Tab_21614_001 = 18011 } do
        local row = rows and rows:GetDataByKey(id); if row and row.ActivityBGTitle then texts:set_Item(key, row.ActivityBGTitle) end
    end
end

-- Tournaments: the official cups were open for two hours in a month; here each one can be entered and played for as long as it
-- is listed (the server does the same: TenGamesSchedule.cs, which also says why the last ones end on that date)
local cups, LOOP_END = MLuaDataOceanMgr.Instance.LuaBinDataPool:GetDataTable('pbTenGames'), 20250216210000
for i = 1, cups:GetCount() do
    local c = cups:GetDataByIndex(i)
    if c then
        local from, to = c.DisplayDate, c.HideDate; if from < LOOP_END and to > LOOP_END then to = LOOP_END end
        c.OpenDate, c.OpenDateStamp, c.CloseDate, c.CloseDateStamp, c.SettleEndTime, c.SettleEndTimeStamp = from, from, to, to, to, to
        c.OpenGameTime, c.CloseGameTime = { from, 0, 0, 0, 0 }, { to, 0, 0, 0, 0 }
    end
end

local update, open = P.OnUpdatePage, P.OnOpenPage
P.OnUpdatePage = function(self, dt) if update then update(self, dt) end; local ok, e = pcall(UN.tick); if not ok then log(e) end end
P.OnOpenPage = function(self, ...) UN.lobby = self; UN.words(); return open(self, ...) end
)LUA";
// the lobby's menu: its Gallery button opened a web page
static const char k_lua_menu[] = R"LUA(
local M = ...
M.OnBtnUniteComicClick = function() local u = package.loaded.unite; if u then u.gallery() end end
)LUA";
// Event pages whose layout left the game with 1.17.2 (they came up empty): their missions and log-in prizes are still in the
// data, so the standard mission page shows them (k_lua_data takes the few without any mission out of the list)
static const char k_lua_events[] = R"LUA(
local M = ...
local MISSIONS = { 6, 26, 38, 43, 46, 48, 49, 70, 71 }
local create = M.OnCreate
M.OnCreate = function(self, ...)
    create(self, ...)
    for _, m in ipairs(MISSIONS) do local d = self.mActivityModelTypeWidgetDict[m]; if d then d.pref_name = 'pref_ActivityTaskGroupWidget_new' end end
end
)LUA";
// "The next Pokemon to join the fray is...?": eleven of these pages are gone; the one of May 2023 stands in (it shows the right Pokemon)
static const char k_lua_teaser[] = R"LUA(
local M = ...
local GONE, name = {}, M.GetPrefabWidgetName
for w in ('Dodrio Scizor Preheat221011 Preheat221021 Preheat221111 Preheat221123 Preheat221222 Preheat230126 Preheat230227 Preheat230316 Preheat230716'):gmatch('%S+') do
    GONE['pref_ActivityPreheatPokemonWidget_' .. w] = true
end
M.GetPrefabWidgetName = function(self) local n = name(self); return GONE[n] and 'pref_ActivityPreheatPokemonWidget_Preheat230525' or n end
)LUA";
// a mission without a text of its own ("collect 500 of this event's coins"): the name of what it counts
static const char k_lua_mission[] = R"LUA(
local M = ...
local title = M.SetTitlePanel
M.SetTitlePanel = function(self)
    title(self)
    pcall(function()
        local t = self.mActivityTaskInfo:GetTaskSrcData(); if (t.TaskName or '') ~= '' then return end
        local c = t.FinishCondition[1]; if c.ID ~= 52 then return end
        local item = require('M/Lobby/Common/lua_ItemUtil'):GetItemBaseCfg(c.ParamA[1])
        local name = item.ItemName or ''; if name == '' then name = MLuaDataOceanMgr.Instance.LanguageMapPool:GetStrByKey(self.ActivityInfo:GetSrcData().ActivitySubTitle) end
        self.mTitleText.text = self.mTitleText.text:gsub('></color>', function() return '>' .. name .. '</color>' end, 1)
    end)
end
)LUA";
// the Flower Coin Exchange still asked for a field and two parts that 1.17.2 no longer has: its booths stayed empty
static const char k_lua_flower[] = R"LUA(
local M = ...
local status, init = M.HandleExchangeStatus, M.InitData
M.HandleExchangeStatus = function(self, info, open)
    info.srcData = info:GetExchangeSrcData(); local r = status(self, info, open); info.srcData = nil; return r
end
M.Resolution = function(self)                               -- the goods in rows of four; the original deep-copies them first, which never ends
    self.SplitTable = {}
    for i, info in ipairs(self.CurTaskList) do
        if (i - 1) % 4 == 0 then table.insert(self.SplitTable, {}) end
        table.insert(self.SplitTable[#self.SplitTable], info)
    end
    return self.SplitTable
end
M.InitData = function(self, ...)
    local closed = self.gameObject.transform:Find('Panel/SuspensionOfBusiness'); local text = closed:Find('OpenTimeText')
    self.SecondTimeRoot = self.SecondTimeRoot or closed.gameObject; self.secondTimeBg = self.secondTimeBg or text
    self.mSecondOpenTimeText = self.mSecondOpenTimeText or text:GetComponent(typeof(CS.UnityEngine.UI.Text))
    return init(self, ...)
end
)LUA";
static const char k_lua_shelf[] = R"LUA(
local M = ...
local init = M.InitData
M.InitData = function(self, list) for i = 1, #self.item do self.item[i].mFinishText = self.item[i].mFinishText or {} end; return init(self, list) end
)LUA";
// events that are nothing but an empty page; and the mystery shops of 2022 have no row in the lobby's table: every refresh of
// the lobby then ended in an error
static const char k_lua_data[] = R"LUA(
local M = ...
local NO_PAGE, NO_EVENT, visual = { [9] = true, [12] = true, [14] = true, [37] = true }, { [154] = true, [865] = true }, M.CheckIsVisual
M.CheckIsVisual = function(self, id)
    if NO_EVENT[id] then return false end
    return visual(self, id) and not NO_PAGE[self:GetActivityData(id):GetSrcData().ActivityModelType]
end
local extra = M.GetMysteryExtraData
M.GetMysteryExtraData = function(self) return extra(self) or { IsShowOnLobby = 0, BubbleTips = '' } end
)LUA";
static const struct { const char* script; const char* add; } k_lua_added[] = {
    { "@lua_GameLobbyMenuWidget", k_lua_menu }, { "@lua_ActivityPage", k_lua_events }, { "@lua_ActivityPkmWarmUpInfo", k_lua_teaser },
    { "@lua_ActivityTaskGroupEntryWidget", k_lua_mission }, { "@lua_ActivityBreezeExchangeWidget", k_lua_flower }, { "@lua_ActivityBreezeExchangeEntryWidget", k_lua_shelf }, { "@lua_ActivityDataPool", k_lua_data },
};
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
