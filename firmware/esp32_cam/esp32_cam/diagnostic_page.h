#pragma once

const char kDiagnosticPage[] PROGMEM = R"HTML(
<!doctype html><html lang="tr"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-CAM Tanı</title><style>
body{font:14px system-ui,sans-serif;margin:18px;background:#101820;color:#ecf2f5}h1{font-size:21px;margin:0 0 6px}h2{font-size:15px;margin:0 0 8px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:14px}.panel{background:#1b2933;padding:14px;border-radius:8px}
.view{position:relative;width:100%;max-width:480px;min-height:180px;background:#0b1318;border-radius:4px;overflow:hidden}.view img{width:100%;display:block}
canvas{position:absolute;inset:0;width:100%;height:100%;pointer-events:none}
#mask{width:100%;max-width:480px;image-rendering:pixelated;background:#0b1318;border-radius:4px;display:block}
button,input,select{background:#273b48;color:white;border:1px solid #58717f;border-radius:4px;padding:6px 8px;cursor:pointer}
button:hover{background:#324c5c}label{display:inline-flex;align-items:center;gap:4px;margin:4px}input[type=number]{width:70px}
pre{white-space:pre-wrap;word-break:break-word;max-height:210px;overflow:auto;background:#0f1b22;padding:9px;border-radius:4px;font-size:12px}
.values{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px}.values b{font-size:18px;display:block}small{color:#aec5d1}
.legend{display:flex;flex-wrap:wrap;gap:10px;font-size:12px;margin-top:6px}.dot{display:inline-block;width:10px;height:10px;border-radius:50%;margin-right:4px}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:8px}
</style><h1>ESP32-CAM Görüntü İşleme Tanısı</h1>
<p id="connection">Bağlanıyor...</p>
<div class="grid">
<section class="panel">
<h2>Kamera ve ESP32 takibi</h2>
<div class="view"><img id="video" alt="Kamera akışı"><canvas id="overlay" width="320" height="240"></canvas></div>
<div class="row"><button id="toggleStream">Akışı durdur</button><small id="streamStatus">Akış bağlanıyor...</small></div>
<div class="legend">
<span><i class="dot" style="background:#3bf2b4"></i>PERSON_VERIFIED</span>
<span><i class="dot" style="background:#f0ca53"></i>UNVERIFIED / CANDIDATE</span>
<span><i class="dot" style="background:#ff6b6b"></i>NON_PERSON</span>
<span><i class="dot" style="background:#ff9f43"></i>UNCERTAIN</span>
</div>
</section>
<section class="panel">
<h2>ESP32 ön plan maskesi</h2>
<img id="mask" alt="Ön plan maskesi">
<p id="motion"></p>
<small id="maskStatus">Maske güncelleniyor...</small>
</section>
<section class="panel">
<h2>Sayım ve ölçümler</h2>
<div class="values">
<div>Ham giriş<b id="entries">-</b></div><div>Ham çıkış<b id="exits">-</b></div><div>Ham içeride<b id="occupancy">-</b></div>
<div>Kişi giriş<b id="confirmedEntries">-</b></div><div>Kişi çıkış<b id="confirmedExits">-</b></div><div>Doğrulanmış<b id="verifiedOccupancy">-</b></div>
<div>Reddedilen<b id="rejected">-</b></div><div>Bekleyen<b id="pending">-</b></div><div>Belirsiz<b id="uncertain">-</b></div>
<div>İşleme FPS<b id="fps">-</b></div><div>Klasik süre<b id="latency">-</b></div><div>TinyML süre<b id="mlLatency">-</b></div>
<div>Boş SRAM<b id="heap">-</b></div><div>Boş PSRAM<b id="psram">-</b></div><div>Çıkarım<b id="mlCount">-</b></div>
</div>
<p id="inference"></p><p id="calibration"></p><p id="events"></p>
</section>
<section class="panel">
<h2>Ayarlar ve Mod</h2>
<label><input id="verifyToggle" type="checkbox"> <b>TinyML Kişi Doğrulaması Etkin</b></label><br>
<label>Yön <select id="orientation"><option>LEFT_TO_RIGHT</option><option>RIGHT_TO_LEFT</option><option>TOP_TO_BOTTOM</option><option>BOTTOM_TO_TOP</option></select></label><br>
<label>Dış sınır <input id="outside" type="number" min="0.05" max="0.9" step="0.01"></label>
<label>İç sınır <input id="inside" type="number" min="0.1" max="0.95" step="0.01"></label><br>
<label>Piksel eşiği <input id="threshold" type="number" min="2" max="255"></label>
<label>Min alan <input id="area" type="number" min="2" max="4800"></label><br>
<label>Kişi eşiği <input id="personThr" type="number" min="0.1" max="0.99" step="0.01"></label>
<label>Kişi dışı eşiği <input id="nonPersonThr" type="number" min="0.0" max="0.9" step="0.01"></label><br>
<div class="row">
<button id="save">Ayarları kaydet</button>
<button id="calibrate">Arka planı kalibre et</button>
<button id="reset">Sayaçları sıfırla</button>
</div>
</section>
<section class="panel"><h2>Aktif takipler</h2><pre id="tracks"></pre><h2>Son olaylar</h2><pre id="eventData"></pre></section>
<section class="panel"><h2>API inceleyici</h2><div id="inspector">Henüz istek yok</div><pre id="response"></pre><h2>ESP32 istek günlüğü</h2><pre id="requests"></pre></section>
</div><script>
const $=id=>document.getElementById(id), host=location.hostname;
let config=null, tracks=[], refreshing=false, streamWanted=true, streamRetry=null, maskTimer=null, maskLoading=false, maskWatchdog=null;

function startStream(){
  if(!streamWanted||document.hidden)return;
  clearTimeout(streamRetry);
  $('streamStatus').textContent='Akış bağlanıyor...';
  $('video').src=`http://${host}:81/stream?t=${Date.now()}`;
}
function stopStream(){
  clearTimeout(streamRetry);
  $('video').src='';
  $('streamStatus').textContent=streamWanted?'Sekme gizli (duraklatıldı)':'Akış kullanıcı tarafından durduruldu';
}
$('video').onload=()=>{$('streamStatus').textContent='Canlı akış aktif (:81/stream)';};
$('video').onerror=()=>{
  if(!streamWanted||document.hidden)return;
  $('streamStatus').textContent='Akış kesildi, 1.5 sn sonra yeniden bağlanıyor...';
  clearTimeout(streamRetry);
  streamRetry=setTimeout(startStream,1500);
};
$('toggleStream').onclick=()=>{
  streamWanted=!streamWanted;
  $('toggleStream').textContent=streamWanted?'Akışı durdur':'Akışı başlat';
  if(streamWanted)startStream();else stopStream();
};
window.addEventListener('pagehide',()=>{$('video').src='';});
window.addEventListener('beforeunload',()=>{$('video').src='';});
document.addEventListener('visibilitychange',()=>{if(document.hidden)stopStream();else{startStream();scheduleMask(100);refresh();}});

function scheduleMask(delay){
  clearTimeout(maskTimer);
  maskTimer=setTimeout(loadMask,delay);
}
function loadMask(){
  if(document.hidden||maskLoading)return;
  maskLoading=true;
  const started=performance.now();
  const img=new Image();
  clearTimeout(maskWatchdog);
  maskWatchdog=setTimeout(()=>{maskLoading=false;$('maskStatus').textContent='Maske zaman aşımı, yeniden deneniyor...';scheduleMask(500);},4000);
  img.onload=()=>{
    clearTimeout(maskWatchdog);
    $('mask').src=img.src;
    $('maskStatus').textContent=`Maske gecikmesi: ${Math.round(performance.now()-started)} ms`;
    maskLoading=false;
    scheduleMask(350);
  };
  img.onerror=()=>{
    clearTimeout(maskWatchdog);
    $('maskStatus').textContent='Maske alınamadı, yeniden deneniyor...';
    maskLoading=false;
    scheduleMask(800);
  };
  img.src='/api/v1/mask?t='+Date.now();
}

async function api(method,path,body){
  const started=performance.now();
  const controller=new AbortController(), timeout=setTimeout(()=>controller.abort(),5000);
  try{
    const response=await fetch(path,{method,headers:body?{'Content-Type':'application/json'}:{},body:body?JSON.stringify(body):undefined,signal:controller.signal});
    const data=await response.json();
    $('inspector').textContent=`${method} ${path} → HTTP ${response.status} · ${Math.round(performance.now()-started)} ms`;
    $('response').textContent=JSON.stringify(data,null,2);
    if(!response.ok)throw Error(data.error?.message||`HTTP ${response.status}`);
    return data;
  }catch(error){$('connection').textContent=`API hatası: ${error.message}`;throw error;}
  finally{clearTimeout(timeout);}
}

function trackColor(cls){
  if(cls==='PERSON_VERIFIED')return '#3bf2b4';
  if(cls==='NON_PERSON')return '#ff6b6b';
  if(cls==='UNCERTAIN')return '#ff9f43';
  return '#f0ca53';
}
function draw(){
  const c=$('overlay'), ctx=c.getContext('2d');ctx.clearRect(0,0,320,240);
  if(config){
    ctx.lineWidth=2;ctx.strokeStyle='#f0ca53';
    for(const value of [config.boundary_outside,config.boundary_inside]){
      ctx.beginPath();const horizontal=config.orientation.includes('TOP')||config.orientation.includes('BOTTOM');
      const position=config.orientation==='RIGHT_TO_LEFT'||config.orientation==='BOTTOM_TO_TOP'?1-value:value;
      if(horizontal){ctx.moveTo(0,position*240);ctx.lineTo(320,position*240)}else{ctx.moveTo(position*320,0);ctx.lineTo(position*320,240)}ctx.stroke();
    }
  }
  ctx.font='12px system-ui';
  for(const track of tracks){
    const [x,y,w,h]=track.bbox;
    const color=trackColor(track.classification_state);
    ctx.strokeStyle=color;ctx.fillStyle=color;ctx.lineWidth=2;
    ctx.strokeRect(x*320,y*240,w*320,h*240);
    ctx.beginPath();ctx.arc(track.centroid[0]*320,track.centroid[1]*240,3,0,7);ctx.fill();
    const scoreTxt=track.person_score>=0?` (${track.person_score.toFixed(2)})`:'';
    ctx.fillText(`#${track.track_id} ${track.state} ${track.classification_state||''}${scoreTxt}`,x*320,Math.max(13,y*240-4));
  }
}

async function refresh(){
  if(refreshing||document.hidden)return;
  refreshing=true;
  try{
    const d=await api('GET','/api/v1/debug/state');
    const {status,occupancy:occ,tracks:tracking,motion,health,events,inference,requests:logs}=d;
    $('connection').textContent=`${status.device_id} · ${status.boot_session_id} · kare #${status.frame_id} · ${status.calibrated?'kalibre':'kalibrasyon sürüyor'}${occ.verification_enabled?'':' · TinyML kapalı (doğrulanmamış sayım)'}`;
    $('entries').textContent=occ.entries;$('exits').textContent=occ.exits;$('occupancy').textContent=occ.estimated_occupancy+(occ.consistent?'':' ⚠');
    $('confirmedEntries').textContent=occ.confirmed_person_entries??'-';
    $('confirmedExits').textContent=occ.confirmed_person_exits??'-';
    $('verifiedOccupancy').textContent=occ.verified_occupancy??'-';
    $('rejected').textContent=occ.rejected_crossings??0;
    $('pending').textContent=occ.pending_verifications??0;
    $('uncertain').textContent=occ.uncertain_crossings??0;
    if(inference){
      $('mlLatency').textContent=inference.last_inference_latency_ms+' ms';
      $('mlCount').textContent=inference.inference_count;
      $('inference').textContent=`TinyML (${inference.model_quantization}): hazır=${inference.ready} · kuyruk=${inference.queue_depth} · düşen=${inference.dropped_jobs} · son kişi=${inference.last_person_score} · kişi dışı=${inference.last_non_person_score} · arena=${inference.tensor_arena_bytes} B`;
    }else{
      $('mlLatency').textContent='-';$('mlCount').textContent='0';
      $('inference').textContent='TinyML bu derlemede etkin değil';
    }
    $('fps').textContent=health.processing_fps;$('latency').textContent=health.processing_latency_ms+' ms';
    $('heap').textContent=Math.round(health.free_heap_bytes/1024)+' KiB';
    $('psram').textContent=Math.round(health.free_psram_bytes/1024)+' KiB';
    $('calibration').textContent=`Kalibrasyon: ${status.calibration_progress}/${status.calibration_frames}`;
    $('motion').textContent=`Ön plan: ${motion.foreground_pixels} piksel · Blob: ${motion.blob_count}`;
    $('tracks').textContent=JSON.stringify(tracking.tracks,null,2);
    $('eventData').textContent=JSON.stringify(events.events,null,2);
    $('events').textContent=`Aday giriş: ${occ.candidate_entries} · Aday çıkış: ${occ.candidate_exits}`;
    $('requests').textContent=JSON.stringify(logs.requests,null,2);
    tracks=tracking.tracks;draw();
  }catch(error){}finally{refreshing=false;}
}

async function loadConfig(){
  config=await api('GET','/api/v1/config');
  $('orientation').value=config.orientation;
  $('outside').value=config.boundary_outside;
  $('inside').value=config.boundary_inside;
  $('threshold').value=config.pixel_threshold;
  $('area').value=config.min_blob_area;
  $('verifyToggle').checked=!!config.verification_enabled;
  $('personThr').value=config.person_threshold;
  $('nonPersonThr').value=config.non_person_threshold;
  draw();
}
$('verifyToggle').onchange=async()=>{
  try{config=await api('POST','/api/v1/config',{verification_enabled:$('verifyToggle').checked});refresh();}
  catch(error){$('verifyToggle').checked=!!config?.verification_enabled;}
};
$('save').onclick=async()=>{
  try{
    config=await api('POST','/api/v1/config',{
      orientation:$('orientation').value,
      boundary_outside:Number($('outside').value),
      boundary_inside:Number($('inside').value),
      pixel_threshold:Number($('threshold').value),
      min_blob_area:Number($('area').value),
      verification_enabled:$('verifyToggle').checked,
      person_threshold:Number($('personThr').value),
      non_person_threshold:Number($('nonPersonThr').value)
    });
    draw();refresh();
  }catch(error){}
};
$('calibrate').onclick=()=>api('POST','/api/v1/calibrate',{}).catch(()=>{});
$('reset').onclick=()=>api('POST','/api/v1/reset',{}).catch(()=>{});
startStream();
loadConfig().catch(()=>{});
refresh();
scheduleMask(250);
setInterval(refresh,600);
</script></html>
)HTML";
