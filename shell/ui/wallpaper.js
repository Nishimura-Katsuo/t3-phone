'use strict';
// Rasterize the wallpaper only when its palette changes. Applying a CSS filter
// to a live full-screen SVG is expensive on a software WebKit backend.
const wallpaperSVG = `<svg width="1080" height="2340" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 360 780" preserveAspectRatio="xMidYMid slice">
  <defs>
    <linearGradient id="deep" x1=".85" y1="0" x2=".1" y2="1">
      <stop stop-color="#091126"/><stop offset=".3" stop-color="#12223e"/><stop offset=".61" stop-color="#255283"/><stop offset="1" stop-color="#091426"/>
    </linearGradient>
    <radialGradient id="sky" cx=".8" cy=".43" r=".52" gradientTransform="translate(-.08 .06) rotate(-25 .8 .43)">
      <stop stop-color="#64eadc"/><stop offset=".45" stop-color="#238caa" stop-opacity=".8"/><stop offset="1" stop-color="#07233c" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="swell" x1=".5" y1=".45" x2=".91" y2=".62">
      <stop stop-color="#102642"/><stop offset=".3" stop-color="#36538e"/><stop offset=".69" stop-color="#7591e6"/><stop offset=".94" stop-color="#8dcbe3"/><stop offset="1" stop-color="#4c85bc"/>
    </linearGradient>
    <linearGradient id="mist" x1=".3" y1=".25" x2=".6" y2=".83">
      <stop stop-color="#03132c"/><stop offset=".15" stop-color="#114763"/><stop offset=".48" stop-color="#0a9baf"/><stop offset=".8" stop-color="#47d6cc"/><stop offset="1" stop-color="#d7ffd3"/>
    </linearGradient>
    <linearGradient id="crest" gradientUnits="userSpaceOnUse" x1="160" x2="263" y1="280" y2="502">
      <stop stop-color="#071a38"/><stop offset=".25" stop-color="#226698"/><stop offset=".44" stop-color="#5ad7db"/><stop offset=".57" stop-color="#b4ffdf"/><stop offset=".74" stop-color="#18c0c5"/><stop offset="1" stop-color="#075a91"/>
    </linearGradient>
    <linearGradient id="inside" gradientUnits="userSpaceOnUse" x1="94" y1="436" x2="302" y2="516">
      <stop stop-color="#23b4be"/><stop offset=".35" stop-color="#0c728e"/><stop offset=".78" stop-color="#112b50"/><stop offset="1" stop-color="#0b1d36"/>
    </linearGradient>
    <linearGradient id="rim" gradientUnits="userSpaceOnUse" x1="17" y1="468" x2="369" y2="285">
      <stop stop-color="#377da0"/><stop offset=".34" stop-color="#69ede7"/><stop offset=".6" stop-color="#d9ffea"/><stop offset=".83" stop-color="#a9faf9"/><stop offset="1" stop-color="#39b9d4"/>
    </linearGradient>
    <linearGradient id="tail" x1=".23" y1=".3" x2=".74" y2=".67">
      <stop stop-color="#5198db"/><stop offset=".23" stop-color="#3766ae"/><stop offset=".55" stop-color="#173462"/><stop offset=".88" stop-color="#0b1c37"/><stop offset="1" stop-color="#081529"/>
    </linearGradient>
    <linearGradient id="base" x2="0" y2="1">
      <stop stop-color="#050d1f" stop-opacity="0"/><stop offset=".6" stop-color="#071225" stop-opacity=".5"/><stop offset="1" stop-color="#040d1e"/>
    </linearGradient>
    <path id="curl" d="M-40 607C19 382 284 463 398 180"/>
  </defs>
  <path fill="url(#deep)" d="M0 0H360V780H0z"/>
  <path fill="url(#sky)" d="M0 0H360V780H0z"/>
  <path fill="url(#swell)" d="M-25 283Q39 386 219 363T415 305V716H-25z"/>
  <path fill="url(#mist)" d="M-32 247C53 464 303 218 436 247L455 709H-32z"/>
  <path fill="url(#crest)" d="M-63 281C-2 446 181 302 342 269Q174 539-37 633z"/>
  <path fill="url(#inside)" d="M-40 607C19 382 284 463 398 180L404 820H-60z"/>
  <path fill="url(#rim)" d="M-50 623C3 390 252 453 392 174C277 448 20 406-50 623"/>
  <g fill="none" stroke="#d8ffff" opacity=".34" stroke-width=".55">
    <use href="#curl"/><use href="#curl" y="4"/><use href="#curl" y="10" opacity=".75"/>
    <use href="#curl" y="18" opacity=".55"/><use href="#curl" y="28" opacity=".4"/>
    <use href="#curl" y="40" opacity=".24"/>
  </g>
  <path fill="url(#tail)" d="M-10 674C115 350 355 575 413 141L415 820H-10z"/>
  <path fill="url(#base)" d="M0 460H360V780H0z"/>
</svg>`;

function wallpaperURL(index, miniature = false) {
  if (index === 0) return 'prism.png';
  index--;
  const angle = [0,75,180,0][index] * Math.PI / 180;
  const saturation = [1,1,.88,0][index];
  const c = Math.cos(angle)*saturation, s = Math.sin(angle)*saturation;
  const channel = n => Math.max(0, Math.min(255, Math.round(n))).toString(16).padStart(2, '0');
  const svg = wallpaperSVG.replace(/#[\da-f]{6}/gi, hex => {
    const [r,g,b] = [1,3,5].map(i => parseInt(hex.slice(i,i+2), 16));
    const luma = .213*r + .715*g + .072*b;
    return '#' + channel(luma+c*(r-luma)+s*(b-luma))
      + channel(luma+c*(g-luma)+s*(.143*r+.14*g-.283*b))
      + channel(luma+c*(b-luma)+s*(luma-r));
  });
  const source = miniature ? svg.replace('width="1080" height="2340"', 'width="210" height="108"') : svg;
  return 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(source);
}

function paintWallpaper(index) {
  const canvas = document.getElementById('wallpaper');
  canvas.dataset.theme = String(index);
  const image = new Image();
  image.onload = () => {
    if (canvas.dataset.theme !== String(index)) return;
    const ctx = canvas.getContext('2d', { alpha:false });
    ctx.drawImage(image, 0, 0, canvas.width, canvas.height);
    if (!index) {
      // Keep the bright refractions clear of status text and icon labels.
      const shade = ctx.createLinearGradient(0,0,0,canvas.height);
      for (const [at,color] of [[0,'#02092110'],[.25,'#02092155'],[.36,'#02092100'],
          [.61,'#03091a00'],[.78,'#03091a9c'],[.89,'#03091a30'],[1,'#03091a00']])
        shade.addColorStop(at,color);
      ctx.fillStyle = shade;
      ctx.fillRect(0,0,canvas.width,canvas.height);
    }
    makeFrost(image);
    send('wallpaper');
    wallpaperReady = true;
    preparePages();
  };
  if (!index) image.onerror = () => {
    image.onerror = null;
    image.src = wallpaperURL(1);
  };
  image.src = wallpaperURL(index);
}

// Two tiny drawing surfaces soften the wallpaper once. Averaging shifted
// copies works with local file URLs and never needs canvas pixel access.
function makeFrost(image) {
  const canvas = document.getElementById('frost'), temp = document.createElement('canvas');
  const {width:w, height:h} = canvas;
  temp.width = w;
  temp.height = h;
  const x = temp.getContext('2d',{alpha:false,willReadFrequently:true}), y = canvas.getContext('2d',{alpha:false,willReadFrequently:true});
  y.drawImage(image,0,0,w,h);
  for (const r of [1,1,2]) {
    for (let i=-2; i<=2; ++i) {
      x.globalAlpha = 1/(i+3);
      x.drawImage(canvas,i*r,0);
    }
    for (let i=-2; i<=2; ++i) {
      y.globalAlpha = 1/(i+3);
      y.drawImage(temp,0,i*r);
    }
  }
  y.globalAlpha = 1;
}
