-- UI-only alias. Do not replace the original identity in the profile,
-- networking, player IDs, persistence paths, stats or lobby membership.
local function localLabel(v)
 if type(v)~='string' or #v>2048 or not v:lower():find('iosuser',1,true) then return v end
 local key='[iI][oO][sS][uU][sS][eE][rR]'
 local name=state.displayName or '本地玩家'
 return (v:gsub(key..'%s*%b()',name):gsub('%f[%a]'..key..'%f[%A]',name))
end
local function installLabels()
 if not LUI or not LUI.UIText or state.labels then return end
 local set=LUI.UIText.setText
 if type(set)~='function' then return end
 state.labels=set
 LUI.UIText.setText=function(e,v,...)
  return set(e,localLabel(v),...)
 end
end
local function showLocalName(menu)
 local h=menu.MobileMainHubLayout and menu.MobileMainHubLayout.HeaderLeft
 if not h then return end
 local e=h._lpName
 if not e then
  e=LUI.UIText.new();e.id='LocalDisplayName'
  e:SetAnchorsAndPosition(0,1,0,1,258*_1080p,680*_1080p,20*_1080p,63*_1080p)
  e:SetFont(FONTS.GetFont(FONTS.PrimaryBold.File));e:SetAlignment(LUI.Alignment.Left)
  e:SetRGBFromInt(16777215)
  h:addElement(e);h._lpName=e
 end
 local current=state.displayName or '本地玩家'
 if current~=h._lpNameLast then
  e:SetFontSize((#current>30 and 23 or #current>19 and 28 or 32)*_1080p)
  e:setText(current)
  h._lpNameLast=current
 end
end
