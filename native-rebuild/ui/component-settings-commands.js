import {syncRangeProgress} from './dom.js';
import {t} from './localization.js';

const selects={
  'clock-style':['clock','style'],
  'calendar-theme':['calendar','theme'],'calendar-material':['calendar','material'],
  'performance-material':['performance','material'],'spectrum-style':['spectrum','style'],
  'todayTodo-material':['todayTodo','material'],'almanac-material':['almanac','material'],
  'weather-material':['weather','material'],
  'organizer-material':['organizer','material'],'minimize-engine':['minimize','engine'],
  'taskbar-hide-behavior':['taskbar','hideBehavior'],'radial-material':['radial','material'],
  'dynamicIsland-size':['dynamicIsland','size'],
  'dynamicIsland-material':['dynamicIsland','material'],
};
// Dock dropdowns: [protocol key, option value to wire value (undefined when
// invalid), current confirmed value]. Re-picking the current value sends nothing.
const dockChoices={
  'dock-edge':['edge',value=>['top','bottom','left','right'].includes(value)?value:undefined,dock=>dock.edge??'bottom'],
  'dock-position-mode':['positionMode',value=>['center','left','right'].includes(value)?value:undefined,dock=>dock.positionMode??'center'],
  'dock-launchpad-source':['launchpadSource',value=>['desktop','startMenu','manual'].includes(value)?value:undefined,dock=>dock.launchpadSource??'desktop'],
  'dock-material':['material',value=>value,dock=>dock.material],
  'dock-screen':['screen',(value,dock)=>{
    const screen=Number(value);
    return Number.isInteger(screen)&&screen>=0&&screen<=(dock.screenCount??1)?screen:undefined;
  },dock=>dock.screen??1],
  'dock-running-style':['runningPreview',(value,dock)=>dock.showRunning!==false&&['icon','preview'].includes(value)?value==='preview':undefined,
    dock=>dock.runningPreview??false],
};
const dockRanges={
  'dock-icon-scale':'iconScale','dock-position':'position',
  'dock-position-offset':'positionOffset',
  'dock-bottom-offset':'bottomOffset','dock-icon-spacing':'iconSpacing',
};
const toggles={
  toggle:['clock','enabled','enabled'],
  ...Object.fromEntries(['calendar','performance','spectrum','todayTodo','almanac','weather',
    'organizer','icons','taskbar','minimize','radial','dock'].map(scope=>[`${scope}-toggle`,[scope,'enabled','enabled']])),
  'dock-reflection':['dock','reflection','reflection'],'dock-show-running':['dock','showRunning','showRunning'],
  ...Object.fromEntries(['animation','animateRestore','animateLaunch','animateClose'].map(key=>['dock-'+key,['dock',key,key]])),
  'dock-launchpad-enabled':['dock','launchpadEnabled','launchpadEnabled'],
  'dock-show-start-menu':['dock','showStartMenu','showStartMenu'],
  'dock-system-tray':['dock','systemTray','systemTray'],
  'dock-always-on-top':['dock','alwaysOnTop','alwaysOnTop'],
  'icons-autoHide':['icons','autoHide','enableAutoHide'],'icons-restoreOnInput':['icons','restoreOnInput','showIconsOnAnyInput'],
  'taskbar-transparent':['taskbar','transparent','transparentTaskbar'],'taskbar-autoHide':['taskbar','autoHide','autoHideTaskbar'],
  'taskbar-cornerClock':['taskbarCompanion','cornerClock','cornerClock'],
  'taskbar-cornerClockSeconds':['taskbarCompanion','cornerClockSeconds','cornerClockSeconds'],
  'taskbar-imeIndicator':['taskbarCompanion','imeIndicator','imeIndicator'],
  ...Object.fromEntries(['restore','launch','multiMonitor','unhideTaskbar'].map(key=>[`minimize-${key}`,['minimize',key,key]])),
};
const resets=new Map(['calendar','performance','spectrum','todayTodo','almanac','weather',
  'organizer','icons','taskbar','minimize','radial','dock'].map(scope=>[`${scope}-reset`,scope]));

// Component intent only. The caller owns navigation, lifecycle and the request
// busy guard; the bridge remains authoritative for wire validation and ranges.
export function createComponentSettingsCommands({getState,request,send,showNotice}) {
  return {
    select(id,value) {
      if(Object.hasOwn(dockChoices,id)){
        const [key,toValue,current]=dockChoices[id],dock=getState().dock,next=toValue(value,dock);
        if(next!==undefined&&next!==current(dock))request('dock',key,next);
        return true;
      }
      if(Object.hasOwn(selects,id)){request(...selects[id],value);return true;}
      if(Object.hasOwn(dockRanges,id)){request('dock',dockRanges[id],Number(value));return true;}
      if(id==='dynamicIsland-layer') {
        if(['desktop','above'].includes(value))request('dynamicIsland','topmost',value==='above');
        return true;
      }
      return false;
    },
    action(action) {
      const state=getState();
      if(Object.hasOwn(toggles,action)){
        const [scope,key,property]=toggles[action];request(scope,key,!state[scope][property]);return true;
      }
      if(resets.has(action)){request(resets.get(action),'reset');return true;}
      if(action==='reset'){request('clock','reset');return true;}
      if(action==='calendar-textColor'||action==='calendar-highlightColor'){
        request('calendar',action.slice('calendar-'.length));return true;
      }
      if(action==='weather-location-settings'){send('weather','location-settings');return true;}
      if(action==='dock-summon-clear'){request('dock','summonShortcut',0);return true;}
      if(typeof action==='string'&&action.startsWith('dynamicIsland-')) {
        const key=action.slice('dynamicIsland-'.length);
        if(key==='toggle')request('dynamicIsland','enabled',!state.dynamicIsland.enabled);
        else if(key==='lock')request('dynamicIsland','locked',!state.dynamicIsland.locked);
        else if(['hideFullscreen','topmost','hover','autoHide'].includes(key))request('dynamicIsland',key,!state.dynamicIsland[key]);
        else if(['reset','resetAppearance','expand','collapse','focus','stopFocus'].includes(key))request('dynamicIsland',key);
        return true;
      }
      return false;
    },
    input(target) {
      if(target.matches('[data-setting-slider],[data-setting-number]'))return true;
      const range=target.closest?.('[data-dock-range],[data-organizer-range]');
      if(!range)return false;
      const value=range.valueAsNumber,output=range.closest('[data-setting-range]')?.querySelector('output');
      if(Number.isInteger(value)) {
        const unit=range.dataset.rangeUnit||'';
        if(output)output.textContent=`${value}${unit}`;
        range.setAttribute('aria-valuetext',`${value}${unit}`);
        syncRangeProgress(range);
      }
      return true;
    },
    change(target) {
      if(target.matches('[data-setting-slider],[data-setting-number]'))return true;
      const value=target.valueAsNumber,state=getState();
      if(target.matches('[data-organizer-range]')){
        if(Number.isInteger(value)&&value>=50&&value<=120)request('organizer','iconScale',value);
        return true;
      }
      if(target.matches('[data-dock-range]')) {
        const key=dockRanges[target.id];
        if(key&&Number.isInteger(value))request('dock',key,value);
        return true;
      }
      if(['minimize-durationMs','minimize-unhideDurationMs'].includes(target.id)) {
        const key=target.id.slice('minimize-'.length);
        const min=key==='durationMs'?50:0,max=key==='durationMs'?2000:5000;
        if(state.minimizeStatus==='saving'||state.minimizeStatus==='loading')return true;
        if(Number.isInteger(value)&&value>=min&&value<=max)request('minimize',key,value);
        else {
          target.value=String(state.minimize[key]);
          showNotice(t(`${key==='durationMs'?'动画时长':'任务栏显示时长'}需要填写 ${min} 到 ${max} 毫秒的整数`,
            `${key==='durationMs'?'Animation duration':'Taskbar display duration'} must be an integer between ${min} and ${max} milliseconds.`));
        }
        return true;
      }
      if(target.id==='icons-delay') {
        if(Number.isInteger(value)&&value>=3&&value<=60)request('icons','delay',value);
        else {
          target.value=String(state.icons.autoHideDelay);
          showNotice(t('自动隐藏延迟需要填写 3 到 60 秒的整数','Auto-hide delay must be an integer between 3 and 60 seconds.'));
        }
        return true;
      }
      if(target.id==='clock-style'){request('clock','style',target.value);return true;}
      return false;
    },
  };
}
