<?php
/** Shared public player. Include near closing body tag. */
$miniVrTracks=db()->query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id")->fetchAll();
if($miniVrTracks): ?>
<style>
#music-player{position:fixed;z-index:1000;right:12px;bottom:12px;display:flex;align-items:center;gap:5px;max-width:calc(100vw - 24px);padding:5px 7px;background:#071824ee;border:1px solid #36738d;border-radius:12px;color:white;box-shadow:0 12px 36px #0009;font:13px system-ui;backdrop-filter:blur(12px)}
#music-player button{background:#153849;border:1px solid #43849d;border-radius:50%;width:28px;height:28px;color:white;cursor:pointer;flex-shrink:0}
#music-player .music-toggle{background:#00a9ce;color:#00141d}
#music-player .music-meta{display:flex;flex-direction:column;min-width:0;max-width:120px;overflow:hidden}
#music-player .music-title,#music-player .music-artist{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#music-player .music-artist{color:#9fc2ce;font-size:10px}
#music-player .music-title{font-size:12px}
#music-player .music-minimize{width:24px;height:24px}
body:has(#viewer) #music-player{top:58px;bottom:auto;right:12px;z-index:15}
body:has(#viewer).cardboard #music-player,body:has(#viewer).xr-presenting #music-player{display:none!important}
@media(max-width:600px){body:has(#viewer) #music-player{top:48px;right:8px;padding:5px 8px;gap:5px;max-width:calc(100vw - 16px);border-radius:12px}body:has(#viewer) #music-player button{width:26px;height:26px}body:has(#viewer) #music-player .music-meta{max-width:82px}}
body.music-player-hidden #music-player{display:none}
#music-player.minimized > :not(.music-minimize){display:none!important}
@media(max-width:600px){#music-player{flex-wrap:nowrap}}

/* On phones the shared soundtrack player should stay a compact utility, not a banner. */
@media(max-width:767px){
 body:has(#viewer) #music-player{
  top:48px;right:8px;left:auto;bottom:auto;
  display:flex;flex-wrap:nowrap;gap:3px;
  width:max-content;max-width:calc(100vw - 16px);
  padding:4px 5px;border-radius:10px;
 }
 body:has(#viewer) #music-player button{
  width:24px;height:24px;min-width:24px;padding:0;font-size:11px;
 }
 body:has(#viewer) #music-player .music-meta{max-width:72px;min-width:0}
 body:has(#viewer) #music-player .music-title{font-size:10px}
 body:has(#viewer) #music-player .music-artist,
 body:has(#viewer) #music-player .music-volume{display:none!important}
 body:has(#viewer) #music-player .music-minimize{width:22px;height:22px;min-width:22px}
}

</style>
<div id="music-player" aria-label="Музыкальный плеер">
<button class="music-prev" aria-label="Предыдущий трек">❮</button>
<button class="music-toggle" aria-label="Воспроизвести">▶</button>
<button class="music-next" aria-label="Следующий трек">❯</button>
<div class="music-meta"><strong class="music-title"></strong><small class="music-artist"></small></div>
<input class="music-volume" aria-label="Громкость музыки" type="range" min="0" max="100" value="100" style="width:48px;min-width:30px;accent-color:#00a9ce;margin:0"><button class="music-minimize" aria-label="Свернуть плеер">−</button>
<audio id="music-audio" preload="metadata"></audio>
</div>
<script type="application/json" id="music-tracks-data"><?=json_encode($miniVrTracks,JSON_HEX_TAG|JSON_HEX_AMP|JSON_HEX_APOS|JSON_HEX_QUOT|JSON_UNESCAPED_UNICODE|JSON_UNESCAPED_SLASHES)?></script>
<script src="/assets/music-player.js?v=<?=filemtime(__DIR__.'/music-player.js')?>" defer></script>
<?php endif; ?>
