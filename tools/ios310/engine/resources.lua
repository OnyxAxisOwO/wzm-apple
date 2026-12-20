-- The optional content package list comes from the native iOS downloader.
local function verdanskInstalled(lab)
 if not lab.resourcesReady then return false end
 local ok,data=pcall(function()return native(CDNI,'54a1c71f3a918166')()end)
 if not ok or type(data)~='table' then return false end
 for _,pack in ipairs(data) do
  if pack.type==4 and tostring(pack.map):find('43f09a1075a2731e',1,true) then
   return pack.status==5
  end
 end
 return false
end
local function showContent(o,menu,lab,show)
 local function readPacks()
  if not lab.resourcesReady then return nil end
  local s={n=0,done=0,busy=0,paused=0,total=0,got=0,list={}}
  for _,k in ipairs(native(CDNI,'54a1c71f3a918166')())do
   if k.type==1 or k.type==2 or k.type==4 then
    s.list[#s.list+1]=k
    s.n=s.n+1
    if k.status==5 then s.done=s.done+1 elseif k.status==3 then s.paused=s.paused+1 elseif k.status~=0 then s.busy=s.busy+1 end
    s.total=s.total+(tonumber(k.totalSize) or 0);s.got=s.got+(tonumber(k.downloadedSize) or 0)
   end
  end
  return s
 end
 local ok,s=pcall(readPacks)
 local function reload() if lab.mapOverlay==o then show('content') end end
 local function action(start)
  if lab.mapOverlay~=o then return end
  local freshOk,fresh=pcall(readPacks)
  local cur=(freshOk and fresh) or (ok and s)
  if cur then
   if start then pcall(function()native(CDNI,'76406a9ded35ddad')()end)
   elseif DownloadManager then pcall(function()native(DownloadManager,'49c3daa7c502684d')('user_pause',1)end) end
   for _,k in ipairs(cur.list) do
    if start and (k.status==0 or k.status==3) then pcall(function()native(CDNI,'d405c27a630cef14')(k.index,0)end)
    elseif not start and k.status~=0 and k.status~=5 then pcall(function()native(CDNI,'eaa122ad0637573f')(k.index,1)end) end
   end
  end
  o:Wait(850).onComplete=reload
 end
 fill(o,-787,-342,1574,622,PANEL,.95)
 text(o,'游戏资源',-686,-273,1350,62,48,GOLD,true)
 text(o,'佛丹斯科需额外下载约 2.2 GB，安装完成后再选地图。',-686,-178,1370,46,34,WHITE,true)
 text(o,'额外资源包可能较大，建议连接无线局域网后下载。',-686,-110,1370,48,30,SOFT,true)
 local msg='正在读取资源目录，请稍后刷新。'
 if ok and s then
  msg='已安装 '..s.done..' / '..s.n..' 个额外资源包'
  if s.total>0 then msg=msg..string.format('    %.1f / %.1f GB',s.got/1e9,s.total/1e9) end
  if s.busy>0 then msg=msg..'    下载中 '..s.busy end
  if s.paused>0 then msg=msg..'    已暂停 '..s.paused end
 elseif not ok then msg='无法读取本机资源，请稍后刷新。' end
 text(o,msg,-686,-25,1380,55,36,WHITE,true)
 option(o,'Download','下载额外资源',-685,105,435,100,true,function()action(true)end)
 option(o,'Pause','暂停下载',-216,105,432,100,false,function()action(false)end)
 option(o,'Refresh','刷新进度',248,105,435,100,false,reload)
end
