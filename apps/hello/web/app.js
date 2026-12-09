'use strict';
/* Pure data helpers are also exercised by host tests. Raw frames are retained
   so exports never turn an error or an inapplicable measurement into zero. */
const TinySpecData = (() => {
  const names=['FZ','FY','FXL','NIR','VIS0','UNUSED0','F2','F3','F4','F6','VIS1','UNUSED1','F1','F7','F8','F5','VIS2','UNUSED2'];
  const waveIndices=[12,6,0,7,8,15,1,2,9,13,14,3];
  const wavelengths=[407,424,450,473,516,546,560,596,636,687,748,855];
  const frame=(data,kind)=>data?.frames?.find(f=>f.kind===kind);
  function good(data,kind) {const f=frame(data,kind);return f&&f.error===0&&Array.isArray(f.values)&&f.values.length>0&&(kind!==1||f.values.length===18)&&((data.device_ms-f.timestamp_ms)>>>0)<=10000?f:null;}
  function metrics(data) {
    const color=good(data,5),lux=good(data,6),uv=good(data,2),spec=good(data,1);
    let ra=color?.values?.[5]; if(ra!==undefined)ra=ra>>>0;
    const signedRa=ra===undefined||ra===4294967295?null:(ra|0)/1000;
    const extended=color?.values?.length>=13,calibrationId=extended?color.values[12]:0;
    const illuminance=extended?(calibrationId&&color.values[11]!==4294967295?color.values[11]/1000:null)
      :lux?.values?.[0]===undefined?null:lux.values[0]/1000;
    return {lux:illuminance,calibrationId,cct:color?.values?.[2]>0?color.values[2]:null,
      ra:signedRa,raSource:color?.flags&64?'cnn_direct':'spd_reconstruction',criDiagnostic:!!(color?.flags&16),x:color?.values?.[0]===undefined?null:color.values[0]/1e6,y:color?.values?.[1]===undefined?null:color.values[1]/1e6,
      uv:uv?.values?.[0]??null,spectrum:spec?.values??null,
      relativeSpectrum:spec && data?.relative_spectrum?.timestamp_ms===spec.timestamp_ms && !(spec.flags&1)
        ?data.relative_spectrum:null,saturated:!!(spec?.flags&1),fresh:!!spec};
  }
  // Same limited Hermite tangents as spectrum_display.c: smooth at extrema,
  // bounded within adjacent samples, with the actual wavelength spacing.
  function smoothSpectrum(values,resolution=600,waves=wavelengths) {
    const slopes=waves.slice(1).map((nm,i)=>(values[i+1]-values[i])/(nm-waves[i]));
    const tangent=(a,b)=>!a||!b||Math.sign(a)!==Math.sign(b)?0:Math.sign(a)*Math.min((Math.abs(a)+Math.abs(b))/2,3*Math.min(Math.abs(a),Math.abs(b)));
    const m=values.map((_,i)=>i&&i<values.length-1?tangent(slopes[i-1],slopes[i]):0),points=[[waves[0],values[0]]];
    for(let i=0;i<slopes.length;i++){
      const span=waves[i+1]-waves[i],steps=Math.max(1,Math.ceil(resolution*span/(waves[waves.length-1]-waves[0])));
      for(let j=1;j<=steps;j++){
        const t=j/steps,t2=t*t,t3=t2*t;
        const v=(2*t3-3*t2+1)*values[i]+(t3-2*t2+t)*span*m[i]+(-2*t3+3*t2)*values[i+1]+(t3-t2)*span*m[i+1];
        points.push([waves[i]+span*t,Math.max(Math.min(values[i],values[i+1]),Math.min(Math.max(values[i],values[i+1]),v))]);
      }
    }
    return points;
  }
  function batteryPercent(power) {
    return power?.error===0 && (power.flags&8) && Number.isInteger(power.percentage) && power.percentage>=0 && power.percentage<=100 ? power.percentage : null;
  }
  // Match the device's 51 native 8 nm knots and harmonic monotone tangents.
  function displaySpectrum(spectrum,resolution=600) {
    if(spectrum?.start_nm!==380 || spectrum.step_nm!==1 || spectrum.values?.length!==401)return [];
    const peak=Math.max(1,...spectrum.values),values=Array.from({length:51},(_,i)=>spectrum.values[i*8]/peak);
    const slopes=values.slice(1).map((v,i)=>(v-values[i])/8);
    const endpoint=(a,b)=>{const m=(3*a-b)/2;return !a||Math.sign(m)!==Math.sign(a)?0:Math.sign(a)!==Math.sign(b)&&Math.abs(m)>3*Math.abs(a)?3*a:m;};
    const tangents=values.map((_,i)=>i===0?endpoint(slopes[0],slopes[1]):i===50?endpoint(slopes[49],slopes[48]):!slopes[i-1]||!slopes[i]||Math.sign(slopes[i-1])!==Math.sign(slopes[i])?0:2*slopes[i-1]*slopes[i]/(slopes[i-1]+slopes[i]));
    const points=[[380,values[0]]],steps=Math.max(1,Math.ceil(resolution/50));
    for(let i=0;i<50;i++)for(let j=1;j<=steps;j++) {
      const t=j/steps,t2=t*t,t3=t2*t;
      const v=(2*t3-3*t2+1)*values[i]+(t3-2*t2+t)*8*tangents[i]+(-2*t3+3*t2)*values[i+1]+(t3-t2)*8*tangents[i+1];
      points.push([380+i*8+8*t,Math.max(Math.min(values[i],values[i+1]),Math.min(Math.max(values[i],values[i+1]),v))]);
    }
    return points;
  }
  const spectrumColors=[[380,'#7000ff'],[440,'#1814ff'],[490,'#00b9ff'],[510,'#00e65a'],[550,'#73f500'],[580,'#ffeb00'],[610,'#ff8c00'],[660,'#f5190f'],[780,'#be0f28'],[900,'#641e46']];
  function csvCell(value) {
    let s=value===null||value===undefined?'':String(value);
    if(typeof value==='string'&&/^[=+\-@\t\r]/.test(s))s="'"+s;
    return '"'+s.replace(/"/g,'""')+'"';
  }
  function csv(session,rows) {
    const header=['session_id','label','captured_at','device_ms','lux_est','cct_est_K','ra_est','x_est','y_est','uv_raw','als_raw','fd_status_raw','battery_mV','battery_flags',...names.map(n=>n+'_raw'),'spectral_timestamp_ms','spectral_integration_us','spectral_gain_milli','spectral_flags',...Array.from({length:6},(_,i)=>`error_${i+1}`),'flicker_frequency_mHz','flicker_sample_rate_mHz','flicker_samples','flicker_window_us','flicker_modulation_permille','flicker_status','flicker_peak_energy_permille'];
    const lines=rows.map(r=>{
      const m=metrics(r.data),spec=frame(r.data,1),fd=good(r.data,4),wide=fd?.values?.length>=8;
      return [session.id,session.label,r.capturedAt,r.data.device_ms,m.lux,m.cct,m.ra,m.x,m.y,m.uv,good(r.data,3)?.values?.[0]??null,!wide?fd?.values?.[0]??null:null,
        r.data.power?.error===0&&(r.data.power.flags&8)?r.data.power.battery_mv:null,r.data.power?.error===0?r.data.power.flags:null,...names.map((_,i)=>spec?.error===0?spec.values[i]:null),
        spec?.timestamp_ms??null,spec?.integration_us??null,spec?.gain_milli??null,spec?.flags??null,...Array.from({length:6},(_,i)=>frame(r.data,i+1)?.error??null),...Array.from({length:7},(_,i)=>wide?fd.values[i+1]:null)].map(csvCell).join(',');
    });
    return '\ufeff'+[header.map(csvCell).join(','),...lines].join('\r\n');
  }
  function filter(rows,from,to) {return rows.filter(r=>!from||Date.parse(r.capturedAt)>=from).filter(r=>!to||Date.parse(r.capturedAt)<=to);}
  function json(session,rows) {return JSON.stringify({schema:'tinyspec.measurements.v1',exportedAt:new Date().toISOString(),
    units:{relative_spectrum:'start_nm/step_nm and 401 peak-normalized Runtime values (max 65535); device display uses 51 native 8 nm knots',device_ms:'milliseconds since Runtime boot',illuminance:'millilux',color_xy:'millionths',cct:'kelvin',ra:'signed int32 milli-points; 4294967295=inapplicable',spectral:'raw counts',uv:'raw count; not UV index',flicker:'count=1: FD_STATUS; count=8: reserved, frequency mHz, nominal Fs mHz, samples, nominal window us, modulation per mille, status, peak energy per mille; estimates only'},
    note:'Experimental estimates. Available calibration IDs, relative spectra and raw readings are retained. capturedAt is the phone clock. Records live in this browser origin.',session,samples:rows},null,2);}
  return {batteryPercent,displaySpectrum,spectrumColors,names,waveIndices,wavelengths,smoothSpectrum,frame,good,metrics,csvCell,csv,json,filter};
})();
if(typeof module!=='undefined')module.exports=TinySpecData;
if(typeof document!=='undefined') (async()=>{
  const $=id=>document.getElementById(id),D=TinySpecData;
  let language=0;
  const translations={
  "连接热点控制台或蓝牙客户端时保持唤醒": "Stay awake while a hotspot or Bluetooth client is connected",
  "设备端离开热点页且没有客户端连接时": "When the device leaves the hotspot page with no clients connected",
  "保留时长按实际容量和采样间隔计算": "retention depends on capacity and sample interval",
  "设备端与此页面会同步显示连接结果": "Connection results appear on both the device and this page",
  "请使用正常浏览模式并允许本地存储": "use normal browsing and allow local storage",
  "关闭页面或设备待机会中断记录": "closing this page or device standby interrupts recording",
  "错误码和单位保留在导出文件中": "error codes and units are retained in exports",
  "将启动页面设为对应页可启用": "select either as the startup page to enable it",
  "电池图标内显示两位电量数字": "Show two-digit battery level inside the icon",
  "首页和实时测量使用所选来源": "The home page and live measurements use the selected source",
  "低电压保护继续由设备执行": "Device low-voltage protection remains active",
  "断线或旧帧不会写成新数据": "Disconnected or stale frames are never stored as new readings",
  "显示与操作设置已恢复默认": "Display and control defaults restored",
  "显示估算值与原始测量状态": "Shows estimates and raw measurement status",
  "结束时间不能早于开始时间": "End time must be after start time",
  "记录保存在当前手机浏览器": "Records are stored in this browser",
  "进入此页面后读取设备配置": "Device settings load when this page opens",
  "重启和休眠唤醒后继续生效": "retained after restart and wake",
  "页面需保持打开并连接设备": "Keep this page open and connected to the device",
  "但重启后不会恢复新配置": "but the new settings will not be restored after restart",
  "原始通道数据见下方明细": "raw channels are listed below",
  "去实时页面保存第一束光": "save your first reading on the live page",
  "存储空间不足或写入失败": "Storage full or write failed",
  "已自动开始扫描附近网络": "Scanning nearby networks automatically",
  "恢复显示与操作默认设置": "Restore display and control defaults",
  "断电可能丢失尚未写入的": "Power loss may discard the unwritten",
  "查看原始通道与采样状态": "View raw channels and sample status",
  "自动采样时屏幕保持关闭": "The screen stays off during automatic sampling",
  "色度页和调试页默认隐藏": "chromaticity and debug pages are hidden by default",
  "请检查密码和距离后重试": "check the password and distance, then retry",
  "即将熄屏启动自动监测": "Starting automatic monitoring with the screen off",
  "可重新扫描或手动输入": "rescan or enter manually",
  "启动或休眠唤醒时生效": "start or wake",
  "启动页面下次启动生效": "the startup page takes effect on next launch",
  "帧已保存在当前浏览器": "frames saved in this browser",
  "开始记录或保存一帧后": "After recording or saving a reading",
  "扫描完成后可直接选择": "Select a network after scanning",
  "此时间范围内没有记录": "No records in this time range",
  "热点与网页服务会关闭": "the hotspot and web service stop",
  "请使用电池供电并拔除": "Use battery power and unplug",
  "请检查浏览器存储空间": "check browser storage space",
  "不单独参与长按轮换": "is excluded from long-press page rotation",
  "保存后按新顺序切换": "The new order applies after saving",
  "后双击启动自动监测": "then double-click to start automatic monitoring",
  "始终由重建光谱计算": "always uses the reconstructed spectrum",
  "实时光谱页固定显示": "the live spectrum page always shows",
  "当前浏览器本地保存": "Saved locally in this browser",
  "显示与背光立即生效": "Display and backlight changes apply immediately",
  "本地存储版本已变化": "Local storage version changed",
  "离开设备配网页面后": "after leaving the device network setup page",
  "自动监测已排队启动": "Automatic monitoring is queued",
  "设备记录配置已保存": "Device recording settings saved",
  "输入所选网络的密码": "Enter the selected network password",
  "选择网络并输入密码": "Select a network and enter its password",
  "重新扫描或手动输入": "rescan or enter manually",
  "重新进入此页可重试": "reopen this page to retry",
  "长按切换页面的顺序": "Long-press page order",
  "页面关闭或记录中断": "page closed or recording interrupted",
  "不代表互联网可达": "does not indicate Internet access",
  "保持与设备的连接": "Stay connected to the device",
  "光与色的现场笔记": "Field notes on light and color",
  "后再启动自动监测": "before starting automatic monitoring",
  "导出游标没有前进": "Export cursor did not advance",
  "正在准备本地存储": "Preparing local storage",
  "正在完成本帧写入": "Finishing the current write",
  "正在读取附近网络": "Reading nearby networks",
  "此手势不启动记录": "this gesture does not start recording",
  "设备缓存每秒读取": "Device cache is read every second",
  "设备页面顺序无效": "Invalid device page order",
  "请先检查记录状态": "check recording status first",
  "读取本地记录失败": "Failed to read local records",
  "连接页内单击切换": "Click on the connection page to switch between",
  "配网时若手机提示": "If your phone reports",
  "与设备同源光谱": "Same spectrum as the device",
  "保存后立即生效": "Applies immediately after saving",
  "修改后点击保存": "Save after making changes",
  "刷新后仍可查询": "available after refresh",
  "已读取设备设置": "Device settings loaded",
  "开放网络可留空": "leave empty for open networks",
  "开放网络请留空": "leave empty for open networks",
  "当前读数已保存": "Current reading saved",
  "按你的习惯使用": "Make it yours",
  "按保存时间排列": "Ordered by save time",
  "换手机前请导出": "Export before changing phones",
  "本地写入已取消": "Local write cancelled",
  "本地存储不可用": "Local storage unavailable",
  "本机浏览器保存": "Saved in this browser",
  "标定光谱不可用": "Calibrated spectrum unavailable",
  "正在扫描附近的": "Scanning nearby",
  "此操作无法撤销": "This action cannot be undone",
  "环境光原始计数": "Ambient light raw counts",
  "电量为电压估算": "Battery level is estimated from voltage",
  "的光谱能量比例": "spectral energy ratio",
  "紫外线指数分级": "UV index levels",
  "自动监测已启动": "Automatic monitoring started",
  "设备低功耗记录": "Device low-power recording",
  "设备响应不完整": "Incomplete device response",
  "设备设置未确认": "Device settings not confirmed",
  "设置保存在设备": "Settings are saved on the device",
  "请等待设备取得": "wait for the device to obtain",
  "请选择保留连接": "choose to stay connected",
  "调整筛选后再试": "adjust the filters and retry",
  "还没有测量记录": "No measurements yet",
  "连接后自动保存": "saved automatically after connection",
  "连接结果以取得": "Connection success requires obtaining",
  "下次启动恢复": "restored on next launch",
  "不是电池续航": "not battery runtime",
  "中文通常每字": "Chinese usually uses per character",
  "也可手动填写": "or enter manually",
  "仍可手动填写": "manual entry is still available",
  "会在这里出现": "they appear here",
  "你的测量笔记": "Your measurement notes",
  "保存当前读数": "Save current reading",
  "保存设备设置": "Save device settings",
  "保存设备配置": "Save device configuration",
  "保守预计保留": "estimated retention",
  "光谱重建计算": "Reconstructed spectrum",
  "关闭自动待机": "Disable automatic standby",
  "删除此组记录": "Delete this session",
  "原始通道响应": "Raw channel response",
  "可以覆盖记录": "may overwrite records",
  "可在这里启动": "Start here",
  "启动自动监测": "Start automatic monitoring",
  "实验光谱估计": "Experimental spectral estimate",
  "导出设备记录": "Export device records",
  "已保存到设备": "Saved to device",
  "恢复上次页面": "Restore last page",
  "手动模式生效": "Applies in manual mode",
  "把这束光留住": "Keep this light",
  "支持中文名称": "Chinese network names supported",
  "改为选择附近": "Select nearby",
  "无效测量参数": "Invalid measurement parameters",
  "无法保存记录": "Cannot save records",
  "无需手机连接": "No phone connection needed",
  "暂无有效光谱": "No valid spectrum",
  "未保存新配置": "New settings not saved",
  "本次连接可用": "This connection is available",
  "查看实时测量": "View live measurements",
  "标定相对光谱": "Calibrated relative spectrum",
  "正在连接网络": "Connecting to network",
  "正在连接设备": "Connecting to device",
  "每批写入帧数": "Frames per write batch",
  "没有可选网络": "No networks available",
  "浏览器不支持": "Browser does not support",
  "看看此刻的光": "Light, right now",
  "等待有效数据": "Waiting for valid data",
  "等待配置网络": "Waiting for network setup",
  "记录区不可用": "Recording area unavailable",
  "记录操作失败": "Recording operation failed",
  "设备请求失败": "Device request failed",
  "设备连接中断": "Device connection lost",
  "请靠近路由器": "move closer to the router",
  "输入网络名称": "Enter network name",
  "这是存储估计": "This is a storage estimate",
  "这是开放网络": "This is an open network",
  "连续记录最多": "Continuous recording is limited to",
  "选择一组记录": "Select a session",
  "配网仍可使用": "network setup remains available",
  "重新连接设备": "Reconnect device",
  "与设备一致": "same as device",
  "传感器饱和": "Sensor saturated",
  "光谱页显示": "Show on spectrum page",
  "加密网络为": "Secured networks require",
  "区分大小写": "case-sensitive",
  "可手动填写": "enter manually",
  "可用记录区": "recording space",
  "后双击启动": "then double-click to start",
  "后自动保存": "saved automatically afterward",
  "实时测量和": "Live measurements and",
  "密码为空或": "password empty or",
  "屏幕与背光": "Screen and backlight",
  "扫描未完成": "Scan incomplete",
  "按键或接入": "press a button or connect",
  "按键或插入": "press a button or plug in",
  "显示最强的": "showing the strongest",
  "未发现网络": "No networks found",
  "未命名测量": "Untitled measurement",
  "未标定估算": "Uncalibrated estimate",
  "检查参数或": "check parameters or",
  "热点会关闭": "the hotspot closes",
  "热点会断开": "the hotspot disconnects",
  "电量百分比": "Battery percentage",
  "的全部记录": "and all its records",
  "等待第一帧": "Waiting for first frame",
  "紫外线指数": "UV index",
  "网络已连接": "Network connected",
  "记录已停止": "recording stopped",
  "记录数据和": "recorded data and",
  "设备已断开": "Device disconnected",
  "设置已保存": "Settings saved",
  "设置未保存": "Settings not saved",
  "请刷新页面": "refresh this page",
  "请升级配套": "Please upgrade the matching",
  "请手动填写": "enter manually",
  "请稍后停止": "please stop shortly",
  "请稍后扫描": "scan again shortly",
  "请重新提交": "submit again",
  "请降低光强": "reduce light intensity",
  "跟随环境光": "Follow ambient light",
  "连接后保存": "Saved after connection",
  "连接并保存": "Connect and save",
  "避免误关屏": "to avoid a blank screen",
  "重启后保留": "retained after restart",
  "重连后继续": "resumes on reconnection",
  "随身光谱仪": "Portable spectrometer",
  "非电池续航": "not battery runtime",
  "页面与按键": "Pages and buttons",
  "下移调整": "move down to reorder",
  "主要页面": "Main pages",
  "主频估算": "dominant frequency estimate",
  "也可开启": "or enable",
  "书桌台灯": "Desk lamp",
  "使用上移": "Move up or",
  "使用当前": "Uses the current",
  "保存失败": "Save failed",
  "信号不足": "Insufficient signal",
  "停止记录": "Stop recording",
  "光谱饱和": "Spectrum saturated",
  "光质概览": "Light quality",
  "光质页的": "On the light quality page",
  "删除失败": "Delete failed",
  "加密网络": "Secured network",
  "单次读数": "Single reading",
  "原始光谱": "Raw spectrum",
  "原始计数": "Raw counts",
  "原始通道": "Raw channels",
  "可用空间": "available space",
  "名称需为": "name must be",
  "启动页面": "Startup page",
  "固定亮度": "Fixed brightness",
  "存储容量": "storage capacity",
  "实时光谱": "Live spectrum",
  "实时测量": "Live measurements",
  "实验标定": "Experimental calibration",
  "密码需为": "Password must be",
  "尚未读取": "Not loaded",
  "尚未配置": "Not configured",
  "开始时间": "Start time",
  "开始记录": "Start recording",
  "开放网络": "Open network",
  "循环记录": "circular recording",
  "手动亮度": "Manual brightness",
  "手动填写": "Enter manually",
  "手动输入": "Manual entry",
  "接近上限": "Near limit",
  "断线暂停": "paused while disconnected",
  "无互联网": "No Internet",
  "无需密码": "no password needed",
  "显示原始": "Show raw",
  "显示密码": "Show password",
  "显色指数": "Color rendering index",
  "显色调试": "CRI debug",
  "暂无数据": "No data",
  "最近错误": "last error",
  "未占用的": "unused",
  "本地存储": "Local storage",
  "查询失败": "Query failed",
  "正在保存": "Saving",
  "正在导出": "Exporting",
  "正在扫描": "Scanning",
  "正在等待": "Waiting for",
  "正在记录": "Recording",
  "正在读取": "Loading",
  "正在连接": "Connecting",
  "每秒更新": "updated every second",
  "测量名称": "Measurement name",
  "测量明细": "Measurement details",
  "测量记录": "Measurements",
  "电池电量": "Battery level",
  "白点超界": "White point out of range",
  "直接输出": "Direct output",
  "相关色温": "Correlated color temperature",
  "相对光谱": "Relative spectrum",
  "积分时间": "Integration time",
  "空闲待机": "Idle standby",
  "窗边日光": "Window daylight",
  "等待数据": "Waiting for data",
  "等待采样": "Waiting for sample",
  "紫外通道": "UV channel",
  "结束时间": "End time",
  "背光模式": "Backlight mode",
  "自动增益": "Automatic gain",
  "蓝光比例": "Blue light ratio",
  "记录完成": "Recording complete",
  "记录间隔": "Recording interval",
  "设备在线": "Device online",
  "设备设置": "Device settings",
  "请先导出": "export first",
  "请求无效": "Invalid request",
  "读取失败": "Load failed",
  "读取状态": "Read status",
  "近似估计": "Approximate estimate",
  "连接保留": "connection retained",
  "连接失败": "Connection failed",
  "连接网络": "Connected network",
  "配网保留": "network settings retained",
  "配置保存": "Settings saved",
  "采样溢出": "Sample overflow",
  "采样间隔": "Sample interval",
  "采集窗口": "capture window",
  "重新扫描": "Rescan",
  "隐藏密码": "Hide password",
  "隐藏数字": "Hide digits",
  "隐藏网络": "Hidden network",
  "上一页": "Previous",
  "下一次": "Next",
  "下一页": "Next",
  "个信号": "signals",
  "个网络": "networks",
  "关闭后": "When disabled",
  "原因码": "Reason code",
  "后配置": "before configuring",
  "安装新": "Installing a new",
  "已中断": "Interrupted",
  "已保存": "Saved",
  "已取得": "Obtained",
  "已完成": "Complete",
  "已提交": "Submitted",
  "已连接": "Connected",
  "帧上限": "frame limit",
  "旧固件": "legacy firmware",
  "查询到": "found",
  "秒间隔": "second interval",
  "紫外线": "Ultraviolet",
  "记录中": "Recording",
  "请升级": "Please upgrade",
  "请重试": "please retry",
  "连接和": "connection and",
  "附近的": "Nearby",
  "上移": "Move up",
  "下移": "Move down",
  "不是": "not",
  "中等": "Moderate",
  "为准": "required",
  "估算": "Estimate",
  "估计": "Estimate",
  "例如": "e.g.",
  "信道": "channel",
  "光谱": "Spectrum",
  "分钟": "min",
  "删除": "Delete",
  "刷新": "Refresh",
  "取得": "obtain",
  "名称": "Name",
  "地址": "address",
  "字符": "characters",
  "字节": "bytes",
  "实时": "Live",
  "密码": "Password",
  "导出": "Export",
  "尾批": "tail batch",
  "待写": "pending",
  "很高": "Very high",
  "手动": "Manual",
  "找到": "Found",
  "指数": "Index",
  "支持": "Supports",
  "时间": "Time",
  "显示": "Show",
  "曲线": "Curve",
  "最低": "minimum",
  "最多": "maximum",
  "来源": "Source",
  "极高": "Extreme",
  "查询": "Query",
  "标签": "tab",
  "正常": "Normal",
  "照度": "Illuminance",
  "状态": "Status",
  "等级": "Level",
  "网络": "network",
  "自动": "Automatic",
  "色度": "Chromaticity",
  "色温": "Color temperature",
  "设备": "Device",
  "达到": "Reached",
  "连接": "Connection",
  "退出": "exit",
  "通道": "Channel",
  "配网": "Network setup",
  "错误": "error",
  "隐藏": "Hide",
  "频闪": "Flicker",
  "饱和": "Saturated",
  "首页": "Home",
  "默认": "Default",
  "个": "",
  "低": "Low",
  "前": "ago",
  "占": "of",
  "天": "days",
  "帧": "frames",
  "秒": "s",
  "第": "Page",
  "页": "pages",
  "高": "High",
  "语言": "Language",
  "界面语言": "Interface language",
  "中文": "中文",
  "语言 / Language": "Language",
  "界面语言 / Interface language": "Interface language",
  "加密网络为 8–63 个 ASCII 字符，开放网络可留空。": "Use 8–63 ASCII characters for secured networks; leave empty for open networks.",
  "光谱页显示 BL 蓝光比例": "Show BL blue light ratio on the spectrum page",
  "使用上移、下移调整。CIE 1931 色度页和调试页默认隐藏；将启动页面设为对应页可启用。连接页内单击切换 Wi-Fi / Bluetooth；Bluetooth 不单独参与长按轮换。保存后按新顺序切换。": "Use Move up and Move down to reorder pages. CIE 1931 chromaticity and debug pages are hidden by default; select either as the startup page to enable it. Click on the connection page to switch Wi-Fi / Bluetooth. Bluetooth is excluded from long-press rotation. The new order applies after saving.",
  "配网时若手机提示“无互联网”，请选择保留连接。连接结果以取得 IP 为准，不代表互联网可达。": "If your phone reports “No Internet”, choose to stay connected. An assigned IP confirms the connection; it does not indicate Internet access."
};
  function t(text){if(text==null)return text;return language===1?(translations[String(text)]??String(text).replace(/[\u4e00-\u9fff]+/g,word=>translations[word]??word).replace(/、/g,', ').replace(/，/g,', ').replace(/；/g,'; ').replace(/。/g,'. ').replace(/：/g,': ').replace(/（/g,' (').replace(/）/g,')')):text;}
  function tr(parts,...values){return parts.reduce((out,part,i)=>out+t(part)+(i<values.length?values[i]:''),'');}
  // Capture original markup once; never walk user-generated records or SSIDs.
  const staticText=[],staticAttributes=[];
  const walker=document.createTreeWalker(document.documentElement,NodeFilter.SHOW_TEXT);
  while(walker.nextNode()){const node=walker.currentNode;if(/[\u4e00-\u9fff]/.test(node.data)&&!['SCRIPT','STYLE'].includes(node.parentElement?.tagName))staticText.push([node,node.data]);}
  document.querySelectorAll('[aria-label],[placeholder]').forEach(node=>{for(const attr of ['aria-label','placeholder'])if(node.hasAttribute(attr))staticAttributes.push([node,attr,node.getAttribute(attr)]);});
  function setLanguage(value){
    language=value===1?1:0;document.documentElement.lang=language?'en':'zh-CN';
    for(const [node,original] of staticText)if(node.isConnected)node.data=t(original);
    for(const [node,attr,original] of staticAttributes)node.setAttribute(attr,t(original));
  }

  let latest=null,latestAt=0,online=false,current='live',manual=false,scanList=[],scanning=false,db=null,dbFailed=false;
  let session=null,count=0,lastRecorded=0,lastFrame=null,writing=false,records=[],selected=null,page=0,storageReady=false;
  let requestQueue=Promise.resolve(),scanTimer=null,pollTimer=null,pollBusy=false,stopped=false;
  function message(s){$('app-message').textContent=s;$('app-message').hidden=false;clearTimeout(message.timer);message.timer=setTimeout(()=>$('app-message').hidden=true,7000);}
  function api(path,options={}) {
    const task=async()=>{const controller=new AbortController(),timer=setTimeout(()=>controller.abort(),10000);
      try{const response=await fetch(path,{cache:'no-store',...options,signal:controller.signal});let data;
        try{data=await response.json();}catch{throw new Error(t('设备响应不完整，请重试'));}
        if(!response.ok)throw new Error(t(data.message)||tr`设备请求失败 (${response.status})`);if(data.message)data.message=t(data.message);return data;
      }finally{clearTimeout(timer);}};
    const result=requestQueue.then(task,task);requestQueue=result.catch(()=>{});return result;
  }
  const pageNames=[t('光谱'),t('色度'),t('色温 / 显色调试'),t('连接 · Wi-Fi'),t('紫外线'),t('频闪'),t('连接 · Bluetooth 标签'),t('光质概览')];
  let settingsLoaded=false,settingsBusy=false,settingsOrder=[],settingsHasUV=false;
  const settingsPageVisible=id=>id!==4||settingsHasUV;
  function renderPageOrder(){
    $('setting-page-order').replaceChildren();
    const slots=settingsOrder.map((id,index)=>settingsPageVisible(id)?index:-1).filter(index=>index>=0);
    slots.forEach((slot,index)=>{
      const id=settingsOrder[slot];
      const item=document.createElement('li'),name=document.createElement('span');name.className='page-name';name.textContent=t(pageNames[id]);item.append(name);
      for(const [delta,label] of [[-1,t('上移')],[1,t('下移')]]){
        const target=index+delta,targetSlot=slots[target];
        const button=document.createElement('button');button.type='button';button.className='secondary';button.textContent=label;button.setAttribute('aria-label',label+' '+t(pageNames[id]));button.disabled=targetSlot===undefined;
        button.addEventListener('click',()=>{[settingsOrder[slot],settingsOrder[targetSlot]]=[settingsOrder[targetSlot],settingsOrder[slot]];renderPageOrder();$('setting-page-order').children[target].querySelectorAll('button')[delta===-1?0:1].focus();});item.append(button);
      }
      $('setting-page-order').append(item);
    });
  }
  function renderSettings(data){
    setLanguage(data.language??0);
    if(!Array.isArray(data.page_order)||data.page_order.length!==8||new Set(data.page_order).size!==8||data.page_order.some(id=>!Number.isInteger(id)||id<0||id>7))throw new Error(t('设备页面顺序无效'));
    $('setting-battery').checked=!!data.battery_percent;$('setting-blue').checked=!!data.blue_percent;
    $('setting-backlight').value=String(data.backlight_auto);$('setting-brightness').value=String(data.manual_permille/10);
    $('setting-idle').value=String(data.idle_timeout_s);$('setting-hold').value=String(data.hold_window_ms);
    settingsHasUV=data.has_uv===true;
    const start=$('setting-start');
    start.replaceChildren(new Option(t('恢复上次页面'),'8'));
    pageNames.forEach((name,id)=>{if(settingsPageVisible(id))start.add(new Option(t(name),String(id)));});
    start.value=String(settingsPageVisible(data.start_page)?data.start_page:0);
    $('setting-double-record').checked=!!data.double_click_record;
    $('setting-language').value=String(data.language??0);
    $('setting-ra-source').value=String(data.ra_source??0);
    settingsOrder=data.page_order.slice();renderPageOrder();settingsLoaded=true;
    $('setting-brightness').disabled=!!data.backlight_auto;
  }
  $('setting-backlight').addEventListener('change',()=>{$('setting-brightness').disabled=$('setting-backlight').value==='1';});
  async function loadSettings(){
    if(settingsBusy||settingsLoaded)return;settingsBusy=true;badge('settings-state',t('正在读取'),'');
    try{renderSettings(await api('/api/settings'));$('settings-fields').disabled=false;badge('settings-state',t('已读取设备设置'),'online');$('settings-feedback').textContent=t('修改后点击保存。显示与背光立即生效，启动页面下次启动生效。');}
    catch(error){badge('settings-state',t('读取失败'),'offline');$('settings-feedback').textContent=error.message+t('；重新进入此页可重试。');}
    finally{settingsBusy=false;}
  }
  function settingsBody(){
    const body=new URLSearchParams({battery_percent:$('setting-battery').checked?'1':'0',blue_percent:$('setting-blue').checked?'1':'0',backlight_auto:$('setting-backlight').value,
      manual_permille:String(Math.round(Number($('setting-brightness').value)*10)),idle_timeout_s:$('setting-idle').value,start_page:$('setting-start').value,
      double_click_record:$('setting-double-record').checked?'1':'0',hold_window_ms:$('setting-hold').value,ra_source:$('setting-ra-source').value,language:$('setting-language').value});
    settingsOrder.forEach((id,index)=>body.set('page_'+index,String(id)));return body;
  }
  function refreshLanguageUI(){
    badge('device-state',online?t('设备在线'):t('设备已断开'),online?'online':'offline');
    if(scanning)scanState(t('正在扫描附近的 2.4GHz 网络…'));
    renderLive();updateNetwork();if(latest?.network)renderStatus(latest.network);
    $('manual-toggle').textContent=manual?t('改为选择附近 Wi-Fi'):t('手动填写 SSID');
    const show=$('password').type==='text';$('show-password').textContent=show?t('隐藏'):t('显示');
    $('show-password').setAttribute('aria-label',show?t('隐藏密码'):t('显示密码'));
    if(scanList.length)scanState(tr`找到 ${scanList.length} 个网络`);
    $('record').textContent=session?t('停止记录'):t('开始记录');
    if(!session)$('record-state').textContent=storageReady?t('本机浏览器保存 · 支持 CSV / JSON 导出'):t('本地存储不可用');
    if(db)refreshSessions(selected?.id).catch(()=>{});
    recorderStatus().catch(()=>{});
  }
  async function saveSettings(reset=false){
    if(settingsBusy||!settingsLoaded)return;settingsBusy=true;$('settings-fields').disabled=true;badge('settings-state',t('正在保存'),'');
    try{const previousLanguage=language;const data=await api(reset?'/api/settings/reset':'/api/settings',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:reset?'':settingsBody()});renderSettings(data);if(previousLanguage!==language)refreshLanguageUI();badge('settings-state',t('已保存到设备'),'online');$('settings-feedback').textContent=reset?t('显示与操作设置已恢复默认，记录数据和 Wi-Fi 配网保留。'):t('设置已保存，重启后保留。');}
    catch(error){badge('settings-state',t('保存失败'),'offline');$('settings-feedback').textContent=error.message+t('；设备设置未确认，请重试。');}
    finally{settingsBusy=false;$('settings-fields').disabled=false;}
  }
  $('settings-form').addEventListener('submit',event=>{event.preventDefault();saveSettings();});
  $('settings-reset').addEventListener('click',()=>saveSettings(true));
  $('device-recorder-start').addEventListener('click',async event=>{
    event.target.disabled=true;
    try{
      const body=new URLSearchParams({interval_s:$('device-recorder-interval').value,flush_samples:$('device-recorder-flush').value});
      await api('/api/recorder/config',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
      stopped=true;clearTimeout(pollTimer);clearTimeout(scanTimer);
      const data=await api('/api/recorder/start',{method:'POST'});
      online=false;badge('device-state',t('自动监测已启动'),'');$('device-recorder-state').textContent=data.message;message(data.message);
    }catch(error){stopped=false;message(error.message);pollNow();}
    finally{event.target.disabled=false;}
  });
  $('device-recorder-reconnect').addEventListener('click',()=>{stopped=false;settingsLoaded=false;pollNow();loadSettings();recorderStatus().catch(error=>message(error.message));});
  async function recorderStatus() {
    const data=await api('/api/recorder');
    $('device-recorder-interval').value=data.interval_s;
    $('device-recorder-flush').value=data.flush_samples;
    $('device-recorder-state').textContent=tr`已保存 ${data.records} 帧，RAM 待写 ${data.pending} 帧；可用记录区 ${(data.flash_bytes/1048576).toFixed(2)} MiB，保守预计保留 ${(data.retention_seconds/86400).toFixed(1)} 天（存储容量，非电池续航）。最近错误 ${data.last_error}。`;
    return data;
  }
  $('device-recorder-refresh').addEventListener('click',()=>recorderStatus().catch(e=>message(e.message)));
  $('device-recorder-config').addEventListener('submit',async e=>{
    e.preventDefault();
    try {
      const body=new URLSearchParams({interval_s:$('device-recorder-interval').value,flush_samples:$('device-recorder-flush').value});
      await api('/api/recorder/config',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
      await recorderStatus();message(t('设备记录配置已保存'));
    }catch(error){message(error.message);}
  });
  $('device-recorder-export').addEventListener('click',async e=>{
    e.target.disabled=true;
    try {
      const status=await recorderStatus(),batches=[];
      let batch=0,row=0,done=false;
      while(!done) {
        const body=new URLSearchParams({batch:String(batch),row:String(row)});
        const data=await api('/api/recorder/read',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
        if(data.channels.length)batches.push({...data.batch_info,channels:data.channels});
        done=!!data.done;
        if(!done && data.next_batch===batch && data.next_row===row)throw new Error(t('导出游标没有前进，请重试'));
        batch=data.next_batch;row=data.next_row;
        $('device-recorder-state').textContent=tr`正在导出 ${batches.reduce((n,b)=>n+b.channels.length,0)} 帧…`;
      }
      const payload={schema:'tinyspec.device-records.v3',exportedAt:new Date().toISOString(),
        note:'18 raw uint16 TCS3448 slots per frame. scheduled_ms is reconstructed from batch start + row*interval, wraps at 2^32 ms; actual acquisition jitter is not stored. boot_id distinguishes boots. No LTR390 data or per-frame error records. Exposure/gain shared per batch; gaps start a new batch.',status,batches};
      const url=URL.createObjectURL(new Blob([JSON.stringify(payload,null,2)],{type:'application/json'}));
      const link=document.createElement('a');link.href=url;link.download='tinyspec-device-records.json';link.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
    }catch(error){message(error.message);}finally{e.target.disabled=false;}
  });
  function show(view) {
    if(view==='wifi')view='settings';if(view==='ultraviolet')view='live';
    if(!['live','records','settings'].includes(view))view='live';current=view;
    for(const node of document.querySelectorAll('.view')){node.hidden=node.id!==view;node.classList.toggle('active',node.id===view);}
    for(const node of document.querySelectorAll('[data-go]')){if(node.closest('nav')){if(node.dataset.go===view)node.setAttribute('aria-current','page');else node.removeAttribute('aria-current');}}
    history.replaceState(null,'','#'+view);window.scrollTo(0,0);if(view==='settings'){loadSettings();recorderStatus().catch(error=>message(error.message));}if(view==='records')refreshSessions();if(view==='live'){renderLive();renderUV();}
  }
  document.querySelector('.brand').addEventListener('click',e=>{e.preventDefault();show('live');});
  window.addEventListener('hashchange',()=>show(location.hash.slice(1)));
  document.querySelectorAll('[data-go]').forEach(b=>b.addEventListener('click',()=>show(b.dataset.go)));
  function badge(id,text,cls){$(id).textContent=text;$(id).className='badge '+cls;}
  function setManual(value){manual=value;$('manual-field').hidden=!value;$('manual-toggle').setAttribute('aria-expanded',String(value));$('manual-toggle').textContent=value?t('改为选择附近 Wi-Fi'):t('手动填写 SSID');$('networks').disabled=value||scanning||!scanList.length;updateNetwork();if(value)$('ssid').focus();}
  $('manual-toggle').addEventListener('click',()=>setManual(!manual));
  function updateNetwork(){$('networks').disabled=manual||scanning||!scanList.length;const network=scanList[Number($('networks').value)];
    $('network-meta').textContent=manual?t('手动输入 / 隐藏网络'):network?tr`${network.rssi_dbm} dBm · ${network.auth===0?t('开放网络'):t('加密网络')} · 信道 ${network.channel}`:t('没有可选网络，可手动填写');
    const open=!manual&&network?.auth===0;$('password').disabled=open;$('show-password').disabled=open;
    if(open)$('password').value='';$('password-hint').textContent=open?t('这是开放网络，无需密码。'):t('加密网络为 8–63 个 ASCII 字符，开放网络可留空。');
    $('connect').disabled=scanning||(!manual&&!network);}
  $('networks').addEventListener('change',updateNetwork);
  $('show-password').addEventListener('click',()=>{const show=$('password').type==='password';$('password').type=show?'text':'password';$('show-password').textContent=show?t('隐藏'):t('显示');$('show-password').setAttribute('aria-label',show?t('隐藏密码'):t('显示密码'));});
  function scanState(text){$('scan-state').textContent=text;}
  async function scanResults(){scanTimer=null;
    try{const data=await api('/api/scan');if(data.scanning){scanTimer=setTimeout(scanResults,900);return;}
      if(data.error)throw new Error(t('扫描未完成，可重新扫描或手动输入'));
      const old=manual?null:scanList[Number($('networks').value)]?.ssid;
      const seen=new Set();scanList=(data.networks||[]).filter(n=>n.ssid&&!seen.has(n.ssid)&&seen.add(n.ssid)).sort((a,b)=>b.rssi_dbm-a.rssi_dbm);
      $('networks').replaceChildren();for(const [i,n] of scanList.entries()){const option=document.createElement('option');option.value=String(i);option.textContent=n.ssid;$('networks').append(option);}
      if(!scanList.length){const o=document.createElement('option');o.textContent=t('未发现网络，请手动填写');$('networks').append(o);}
      const index=scanList.findIndex(n=>n.ssid===old);$('networks').value=String(index>=0?index:0);
      scanState(scanList.length?tr`找到 ${scanList.length} 个网络${data.total>16?t(' · 显示最强的 16 个信号'):''}`:t('未发现网络。请靠近路由器，重新扫描或手动输入。'));
    }catch(e){scanState(e.message);}finally{if(!scanTimer){scanning=false;$('scan').disabled=false;updateNetwork();}}
  }
  async function startScan(){clearTimeout(scanTimer);scanTimer=null;scanning=true;$('scan').disabled=true;updateNetwork();scanState(t('正在扫描附近的 2.4GHz 网络…'));
    try{await api('/api/scan',{method:'POST'});await scanResults();}catch(e){scanning=false;$('scan').disabled=false;updateNetwork();scanState(e.message+t('；仍可手动填写。'));}}
  $('scan').addEventListener('click',startScan);
  $('network-form').addEventListener('submit',async e=>{
    e.preventDefault();$('form-error').hidden=true;const ssid=manual?$('ssid').value:scanList[Number($('networks').value)]?.ssid||'';
    const password=$('password').disabled?'':$('password').value;
    if(!ssid||new TextEncoder().encode(ssid).length>32)return formError(t('Wi-Fi 名称需为 1–32 字节，中文通常每字 3 字节。'));
    if(password&&(!/^[\x20-\x7e]{8,63}$/.test(password)))return formError(t('密码需为 8–63 个 ASCII 字符；开放网络请留空。'));
    $('connect').disabled=true;
    try{const data=await api('/connect',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({ssid,password}).toString()});$('password').value='';message(data.message||t('已提交，请等待设备取得 IP'));pollNow();}
    catch(err){formError(err.message);}finally{updateNetwork();}
  });
  function formError(text){$('form-error').textContent=text;$('form-error').hidden=false;}
  function renderStatus(data){
    $('connected-ssid').textContent=data.ssid||'—';$('station-ip').textContent=data.ip||'—';
    const states={0:[t('等待配置网络'),t('选择网络并输入密码，连接后自动保存。'),t('尚未配置')],1:[t('正在连接网络'),t('正在等待 Wi-Fi 连接和 DHCP 地址…'),t('连接后保存')],2:[t('网络已连接'),t('已取得 IP。离开设备配网页面后，热点会关闭，STA 连接保留。'),t('已保存，下次启动恢复')],3:[t('连接失败'),tr`原因码 ${data.reason}。请检查密码和距离后重试。`,t('未保存新配置')],4:[t('已连接，保存失败'),t('本次连接可用，但重启后不会恢复新配置，请重新提交。'),t('保存失败')]};
    const s=states[data.state]||states[0];$('connection-title').textContent=s[0];$('connection-detail').textContent=s[1];$('saved-state').textContent=s[2];
  }
  const fmt=(v,d=1)=>v===null||v===undefined?'—':Number(v).toLocaleString('zh-CN',{maximumFractionDigits:d});
  function renderLive(){const d=latest,m=D.metrics(d),fresh=online&&Date.now()-latestAt<5000&&m.fresh;
    const hasUV=d?.has_uv===true;
    $('uv-metric').hidden=$('als-metric').hidden=!hasUV;
    badge('freshness',fresh?t('实时 · 每秒更新'):online?t('等待有效数据'):t('设备已断开'),fresh?'online':'offline');
    const visible=fresh?m:{lux:null,cct:null,ra:null,x:null,y:null,uv:null,spectrum:null};
    $('lux').textContent=fmt(visible.lux);$('cct').textContent=fmt(visible.cct,0);$('cri').textContent=fmt(visible.ra);
    if(fresh && m.criDiagnostic && m.ra!==null)$('cri').textContent='~'+fmt(m.ra);
    $('cri-source').textContent=m.criDiagnostic?t('白点超界 · 近似估计'):t('实验光谱估计');
    $('lux-source').textContent=m.calibrationId?t('lx · TCS3448 实验标定'):hasUV?t('lx · LTR390 估算'):'lx';
    $('cct-source').textContent=m.calibrationId?t('K · XYZ 实验标定'):t('K · 未标定估算');
    $('xy').textContent=visible.x===null?'—':`${fmt(visible.x,4)} / ${fmt(visible.y,4)}`;$('uv').textContent=fmt(visible.uv,0);
    const percent=online&&Date.now()-latestAt<5000?D.batteryPercent(d?.power):null;
    $('battery').textContent=percent===null?'—':`${percent}%`;
    const als=D.good(d,3),fd=D.good(d,4);$('als-raw').textContent=fresh?fmt(als?.values?.[0]??null,0):'—';$('fd-raw').textContent=fresh&&fd?(fd.values.length>=8?(fd.values[6]===0?Math.round(fd.values[1]/1000)+' Hz':fd.values[6]===2?t('接近上限'):fd.values[6]===3?t('采样溢出'):fd.values[6]===4?t('饱和'):t('信号不足')):'0x'+fd.values[0].toString(16).padStart(2,'0')):'—';
    $('sample-state').textContent=!fresh?t('暂无有效光谱'):m.saturated?t('光谱饱和 · 请降低光强'):
      $('spectrum-mode').value==='raw'?t('原始通道响应'):m.relativeSpectrum?t('标定相对光谱 · 估计'):t('标定光谱不可用');
    $('frame-details').textContent=d?d.frames.map(f=>tr`通道 ${f.kind}: ${f.error?t('错误 ')+f.error:((d.device_ms-f.timestamp_ms)>>>0)+t(' ms 前 / flags ')+f.flags}`).join(' · '):t('暂无数据');
    $('raw-channels').replaceChildren();for(const [i,name] of D.names.entries()){const item=document.createElement('div'),value=document.createElement('b');item.textContent=name;value.textContent=fresh&&m.spectrum?String(m.spectrum[i]):'—';item.append(value);$('raw-channels').append(item);}
    plot(fresh?m.spectrum:null);$('record').disabled=!storageReady||(!session&&!fresh);$('snapshot').disabled=!storageReady||!fresh||writing;
  }
  function renderUV(){
    $('ultraviolet').hidden=latest?.has_uv!==true;
    if($('ultraviolet').hidden)return;
    const connected=online&&Date.now()-latestAt<5000;
    const frame=connected?D.good(latest,2):null;
    const saturated=!!(frame?.flags&1);
    const exposure=frame?.gain_milli>0&&frame?.integration_us>0;
    // Experimental SHSE-UV daylight fit, 2026-12-01; linear extrapolation, negative UVI clamped to zero.
    const counts=exposure?frame.values[0]*18000*400000/(frame.gain_milli*frame.integration_us):null;
    const calibrated=counts!==null&&Number.isFinite(counts)&&frame.values[0]>=0&&frame.values[0]<=0xfffff;
    const uvi=calibrated&&!saturated?Math.max(0,counts*0.0007929572620212456-4.5313114584608165):null;
    const displayed=uvi===null?null:uvi.toFixed(1);
    const rounded=displayed===null?null:Math.round(Number(displayed));
    const bands=[{max:2,label:t('低')},{max:5,label:t('中等')},{max:7,label:t('高')},{max:10,label:t('很高')},{max:Infinity,label:t('极高')}];
    const band=rounded===null?-1:bands.findIndex(entry=>rounded<=entry.max);
    $('uvi-value').textContent=displayed ?? '—';
    $('uv-level').textContent=bands[band]?.label ?? '—';
    $('uv-count').textContent=fmt(frame?.values[0],0);
    $('uv-gain').textContent=exposure?fmt(frame.gain_milli/1000)+'×':'—';
    $('uv-time').textContent=exposure?fmt(frame.integration_us/1000)+' ms':'—';
    $('uv-hero').dataset.band=band;
    $('uv-hero').querySelectorAll('.uv-scale li').forEach((item,index)=>{
      if(index===band)item.setAttribute('aria-current','true');
      else item.removeAttribute('aria-current');
    });
    badge('uv-status',!connected?t('设备已断开'):saturated?t('传感器饱和'):uvi===null?(exposure?t('无效测量参数'):t('等待有效数据')):t('正常'),uvi===null?'offline':'online');
  }
  function plot(values){
    const canvas=$('spectrum'),ctx=canvas.getContext('2d');if(!ctx)return;
    const rect=canvas.getBoundingClientRect();if(!rect.width||!rect.height)return;
    const ratio=Math.min(window.devicePixelRatio||1,3),w=rect.width,h=rect.height;
    canvas.width=Math.round(w*ratio);canvas.height=Math.round(h*ratio);ctx.setTransform(ratio,0,0,ratio,0,0);
    ctx.clearRect(0,0,w,h);ctx.strokeStyle='#2b3d50';ctx.lineWidth=1;
    for(let i=1;i<5;i++){ctx.beginPath();ctx.moveTo(0,h*i/5);ctx.lineTo(w,h*i/5);ctx.stroke();}
    if(!values)return;
    let points;
    if($('spectrum-mode').value==='calibrated') {
      const spectrum=D.metrics(latest).relativeSpectrum;
      if(!spectrum)return;
      points=D.displaySpectrum(spectrum,Math.ceil(w))
        .map(([nm,v])=>[8+(nm-380)*(w-16)/400,h-12-v*(h-30)]);
      if(!points.length)return;
    } else {
      const indices=D.waveIndices.map((v,i)=>i).filter(i=>$('spectrum-f5').checked||D.waveIndices[i]!==15);
      const data=indices.map(i=>values[D.waveIndices[i]]??0),max=Math.max(1,...data);
      points=D.smoothSpectrum(data,Math.ceil(w),indices.map(i=>D.wavelengths[i])).map(([nm,v])=>[8+(nm-407)*(w-16)/448,h-12-v/max*(h-30)]);
    }
    const raw=$('spectrum-mode').value==='raw',left=raw?407:380,right=raw?855:780;
    const rainbow=ctx.createLinearGradient(8+(380-left)*(w-16)/(right-left),0,8+(900-left)*(w-16)/(right-left),0);
    // The edge colors also cover the small padding beyond the wavelength axis.
    for(const [nm,color] of D.spectrumColors)rainbow.addColorStop((nm-380)/520,color);
    const trace=()=>{ctx.moveTo(...points[0]);for(let i=1;i<points.length;i++)ctx.lineTo(...points[i]);};
    ctx.beginPath();trace();ctx.lineTo(points[points.length-1][0],h);ctx.lineTo(points[0][0],h);ctx.closePath();
    ctx.fillStyle=rainbow;ctx.globalAlpha=0.28;ctx.fill();ctx.globalAlpha=1;
    ctx.beginPath();trace();ctx.strokeStyle=rainbow;ctx.lineWidth=2;ctx.lineJoin='round';ctx.lineCap='round';ctx.stroke();
  }
  $('spectrum-f5').onchange=()=>plot(online?D.metrics(latest).spectrum:null);
  $('spectrum-mode').onchange=()=>{
    const raw=$('spectrum-mode').value==='raw';
    $('spectrum-f5').disabled=!raw;
    $('spectrum-left').textContent=raw?'407 nm':'380 nm';
    $('spectrum-right').textContent=raw?'855 nm':'780 nm';
    renderLive();
  };
  window.addEventListener('resize',()=>plot(online?D.metrics(latest).spectrum:null));
  async function pollNow(){if(pollBusy||stopped)return;clearTimeout(pollTimer);pollBusy=true;try{const data=await api('/api/live');latest=data;latestAt=Date.now();online=true;badge('device-state',t('设备在线'),'online');if(data.network)renderStatus(data.network);await maybeRecord();}
    catch(e){online=false;badge('device-state',t('设备连接中断'),'offline');if(session)$('record-state').textContent=tr`已保存 ${count} 帧 · 断线暂停，重连后继续`;}
    finally{pollBusy=false;renderLive();if(current==='live')renderUV();pollTimer=setTimeout(pollNow,1000);}}
  function dbRequest(request){return new Promise((resolve,reject)=>{request.onsuccess=()=>resolve(request.result);request.onerror=()=>reject(request.error);});}
  function transactionDone(tx){return new Promise((resolve,reject)=>{tx.oncomplete=resolve;tx.onerror=()=>reject(tx.error);tx.onabort=()=>reject(tx.error||new Error(t('本地写入已取消')));});}
  async function openStorage(){
    try{if(!globalThis.indexedDB)throw new Error(t('浏览器不支持 IndexedDB'));const open=indexedDB.open('tinyspec-measurements',1);
      open.onupgradeneeded=()=>{const base=open.result;base.createObjectStore('sessions',{keyPath:'id'});const store=base.createObjectStore('samples',{keyPath:'id',autoIncrement:true});store.createIndex('sessionId','sessionId');};
      db=await dbRequest(open);db.onversionchange=()=>{db.close();storageReady=false;message(t('本地存储版本已变化，请刷新页面'));};
      const old=await dbRequest(db.transaction('sessions').objectStore('sessions').getAll());for(const row of old.filter(s=>s.status==='recording')){row.status='interrupted';row.endedAt=row.lastAt||row.startedAt;const tx=db.transaction('sessions','readwrite');const done=transactionDone(tx);tx.objectStore('sessions').put(row);await done;}
      storageReady=true;$('record-state').textContent=t('本机浏览器保存 · 支持 CSV / JSON 导出');await refreshSessions();renderLive();
    }catch(e){dbFailed=true;storageReady=false;$('storage-state').textContent=t('本地存储不可用');$('record-state').textContent=t('无法保存记录：请使用正常浏览模式并允许本地存储。');$('query-message').textContent=t('本地存储不可用，实时测量和 Wi-Fi 配网仍可使用。');}}
  function newSession(label,interval,status='recording'){const bytes=new Uint32Array(2);crypto.getRandomValues(bytes);return{id:Date.now().toString(36)+'-'+Array.from(bytes).map(n=>n.toString(16)).join(''),label:label.trim()||t('未命名测量'),startedAt:new Date().toISOString(),lastAt:null,endedAt:null,intervalMs:interval,status,count:0,device:latest?.network?.mac||null};}
  async function writeSample(target,data){const capturedAt=new Date().toISOString(),next={...target,count:target.count+1,lastAt:capturedAt};const tx=db.transaction(['sessions','samples'],'readwrite'),done=transactionDone(tx);
    tx.objectStore('samples').add({sessionId:target.id,capturedAt,data:JSON.parse(JSON.stringify(data))});tx.objectStore('sessions').put(next);await done;Object.assign(target,next);return next;}
  async function maybeRecord(){if(!session||writing||!online||!D.metrics(latest).fresh)return;const f=D.good(latest,1);if(!f||lastFrame===f.timestamp_ms||Date.now()-lastRecorded<session.intervalMs)return;
    writing=true;try{await writeSample(session,latest);lastRecorded=Date.now();lastFrame=f.timestamp_ms;count=session.count;$('record-state').textContent=tr`正在记录 · 已保存 ${count} 帧 · ${session.intervalMs/1000} 秒间隔`;if(count>=10000)await stopRecording(t('达到 10,000 帧上限，记录已停止'));}
    catch(e){await stopRecording(t('存储空间不足或写入失败，记录已停止'));}finally{writing=false;}}
  async function stopRecording(reason){if(!session)return;const row=session;session=null;row.status='complete';row.endedAt=new Date().toISOString();try{const tx=db.transaction('sessions','readwrite'),done=transactionDone(tx);tx.objectStore('sessions').put(row);await done;}catch{row.status='interrupted';}
    $('record').textContent=t('开始记录');$('record-label').disabled=false;$('interval').disabled=false;$('record-state').textContent=reason||tr`记录完成 · ${row.count} 帧已保存在当前浏览器`;await refreshSessions(row.id);renderLive();}
  $('record').addEventListener('click',async()=>{if(session){if(writing){message(t('正在完成本帧写入，请稍后停止'));return;}return stopRecording();}if(!storageReady||!online||!D.metrics(latest).fresh)return;
    session=newSession($('record-label').value,Number($('interval').value));count=0;lastRecorded=0;lastFrame=null;$('record').textContent=t('停止记录');$('record-label').disabled=true;$('interval').disabled=true;await maybeRecord();renderLive();});
  $('snapshot').addEventListener('click',async()=>{if(!storageReady||!online||!D.metrics(latest).fresh||writing)return;writing=true;renderLive();try{const row=newSession($('record-label').value||t('单次读数'),0,'complete');row.endedAt=row.startedAt;await writeSample(row,latest);message(t('当前读数已保存'));await refreshSessions(row.id);}catch{message(t('保存失败，请检查浏览器存储空间'));}finally{writing=false;renderLive();}});
  async function refreshSessions(preferred){if(!db||!storageReady)return;try{const all=await dbRequest(db.transaction('sessions').objectStore('sessions').getAll());all.sort((a,b)=>b.startedAt.localeCompare(a.startedAt));const keep=preferred||$('session').value;
    $('session').replaceChildren();for(const row of all){const o=document.createElement('option');o.value=row.id;o.textContent=tr`${row.label} · ${new Date(row.startedAt).toLocaleString()} · ${row.count} 帧${row.status==='interrupted'?t(' · 已中断'):''}`;$('session').append(o);}
    if(all.some(r=>r.id===keep))$('session').value=keep;selected=all.find(r=>r.id===$('session').value)||null;await queryRecords();}catch{message(t('读取本地记录失败'));}}
  async function queryRecords(){if(!db||!storageReady)return;const id=$('session').value;if(!id){selected=null;records=[];renderRows();return;}
    const from=$('from').value?new Date($('from').value).getTime():null,to=$('to').value?new Date($('to').value).getTime()+59999:null;
    if(from&&to&&to<from){$('query-message').textContent=t('结束时间不能早于开始时间。');return;}
    const tx=db.transaction(['samples','sessions']);const allPromise=dbRequest(tx.objectStore('samples').index('sessionId').getAll(id)),sessionPromise=dbRequest(tx.objectStore('sessions').get(id));
    const [all,s]=await Promise.all([allPromise,sessionPromise]);selected=s||null;records=D.filter(all,from,to).sort((a,b)=>a.capturedAt.localeCompare(b.capturedAt));page=0;renderRows();}
  function renderRows(){const start=page*50,part=records.slice(start,start+50);$('rows').replaceChildren();for(const row of part){const m=D.metrics(row.data),tr=document.createElement('tr');for(const value of [new Date(row.capturedAt).toLocaleString(),fmt(m.lux),fmt(m.cct,0),fmt(m.ra),m.saturated?t('光谱饱和'):m.calibrationId?t('XYZ 实验标定 / Ra 估算'):t('未标定估算')]){const td=document.createElement('td');td.textContent=value;tr.append(td);}$('rows').append(tr);}
    if(!part.length){const tr=document.createElement('tr'),td=document.createElement('td');td.colSpan=5;td.className='empty';td.textContent=selected?t('此时间范围内没有记录，调整筛选后再试。'):t('还没有测量记录，去实时页面保存第一束光。');tr.append(td);$('rows').append(tr);}
    $('row-count').textContent=tr`${records.length} 帧`;$('query-message').textContent=selected?tr`${selected.label} · 查询到 ${records.length} / ${selected.count} 帧 · ${selected.status==='recording'?t('记录中'):selected.status==='interrupted'?t('页面关闭或记录中断'):t('已完成')}`:t('开始记录或保存一帧后，会在这里出现。');
    $('csv').disabled=$('json').disabled=!records.length;$('delete-session').disabled=!selected||session?.id===selected.id;$('previous').disabled=page===0;$('next').disabled=start+50>=records.length;$('page-number').textContent=tr`第 ${records.length?page+1:0} / ${Math.ceil(records.length/50)} 页`;}
  $('query').addEventListener('submit',e=>{e.preventDefault();queryRecords().catch(()=>message(t('查询失败，请重试')));});$('session').addEventListener('change',()=>queryRecords().catch(()=>message(t('查询失败'))));
  $('previous').addEventListener('click',()=>{page--;renderRows();});$('next').addEventListener('click',()=>{page++;renderRows();});
  function download(ext){if(!selected||!records.length)return;const text=ext==='csv'?D.csv(selected,records):D.json(selected,records),blob=new Blob([text],{type:ext==='csv'?'text/csv;charset=utf-8':'application/json'}),url=URL.createObjectURL(blob),a=document.createElement('a');a.href=url;a.download='tinySpec-'+selected.startedAt.replace(/[:.]/g,'-')+'.'+ext;document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(url),1000);}
  $('csv').addEventListener('click',()=>download('csv'));$('json').addEventListener('click',()=>download('json'));
  $('delete-session').addEventListener('click',async()=>{if(!selected||session?.id===selected.id||!confirm(tr`删除“${selected.label}”的全部记录？此操作无法撤销，请先导出。`))return;
    try{const id=selected.id,tx=db.transaction(['sessions','samples'],'readwrite'),done=transactionDone(tx);tx.objectStore('sessions').delete(id);const cursor=tx.objectStore('samples').index('sessionId').openCursor(IDBKeyRange.only(id));cursor.onsuccess=()=>{const c=cursor.result;if(c){c.delete();c.continue();}};await done;await refreshSessions();}catch{message(t('删除失败，请重试'));}});
  window.addEventListener('pagehide',()=>{stopped=true;clearTimeout(pollTimer);clearTimeout(scanTimer);});
  try{const data=await api('/api/settings');setLanguage(data.language??0);}catch{}
  show(location.hash.slice(1)||'live');openStorage();startScan();pollNow();
})();

const updateLink=typeof document!=='undefined'?document.getElementById('app-update-link'):null;
if(updateLink)updateLink.href=location.protocol+'//'+location.hostname+':8080/';
