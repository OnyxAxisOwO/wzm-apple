local entries = {}
for _,name in ipairs({"LUI","MenuBuilder","OPERATOR","FrontEndScene","PLAYER_DATA","Engine",
                      "DataSources","CDNI","Lobby","MatchRules","Dvar","MP_COMMON"}) do
  entries[#entries+1]=name..(rawget(_G,name) and "+" or "-")
end
if LUI and LUI.primaryRoot and LUI.FlowManager then
  local p=rawget(_G,"ProjectWZMNativeCheck")
  if not p then
    p={count=0}
    rawset(_G,"ProjectWZMNativeCheck",p)
    local function count()
      p.count=p.count+1
      if p.count<7 then LUI.primaryRoot:Wait(250).onComplete=count end
    end
    LUI.primaryRoot:Wait(100).onComplete=count
  end
  entries[#entries+1]="ticks="..p.count
  local flow=LUI.FlowManager.GetFlowManager(LUI.primaryRoot)
  local m=flow and LUI.FlowManager.GetStackTop(flow)
  entries[#entries+1]="menu="..tostring(m and m.name)
  if flow and flow.menuInfoStack then
    for k,v in ipairs(flow.menuInfoStack) do entries[#entries+1]=tostring(v.name) end
  end
end
return table.concat(entries," ")
