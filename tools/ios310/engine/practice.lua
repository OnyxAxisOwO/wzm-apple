-- The in-process solo server only returns nearby bots on the opposing side.
local pins,layer={},nil
local function clearPins()
 if layer then layer:RemoveFromParent();layer=nil;pins={} end
end
local function updatePins(data)
 if not data or data=='' or topMenu() then clearPins();return end
 if not layer then
  layer=LUI.UIElement.new()
  layer.id='LocalTrainingMarkers'
  layer:SetAnchorsAndPosition(0,0,0,0,0,0,0,0)
  root:addElement(layer)
 end
 local seen={}
 for key,m in data:gmatch('(%d+)/(%d+)') do
  local id=tonumber(key)
  seen[id]=true
  local item=pins[id]
  if not item then
   local e=LUI.UIElement.new()
   bounds(e,-40,-28,80,56)
   e:SetupAnchoredElement({attachType=0,entityNum=id,entityTag='j_head',worldOffsetZ=4,
     perspectiveScalingEnabled=false,snapToScreenEdges=false,useDistanceBasedFading=false})
   fill(e,-10,-26,20,20,0x280911,1):SetZRotation(45)
   fill(e,-8,-24,16,16,0xff314d,1):SetZRotation(45)
   fill(e,-3,-19,6,6,0xffffff,1):SetZRotation(45)
   fill(e,-35,-64,70,31,0x250813,.83)
   local label=text(e,'',-35,-62,70,29,22,0xffffff)
   layer:addElement(e)
   item={element=e,label=label}
   pins[id]=item
  end
  if item.value~=m then item.label:setText(m..'米');item.value=m end
 end
 for id,item in pairs(pins) do
  if not seen[id] then item.element:RemoveFromParent();pins[id]=nil end
 end
 if layer.SetHandleTouchTree then layer:SetHandleTouchTree(false) end
end
local function runDrills()
 if not state.inMatch or not LUI or LUI.primaryRoot~=root or not CONDITIONS.InGame() then
  if training then pcall(training) end
  pcall(updateFinisher,false)
  state.practice=false;clearPins();return
 end
 local marks=training()
 pcall(updateFinisher,state.localHost)
 state.iter=(state.iter or 0)+1
 if state.iter%3==1 then pcall(updatePins,marks) end
 root:Wait(24).onComplete=runDrills
end
