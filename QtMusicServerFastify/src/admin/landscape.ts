// Inline scenery shares the desktop player's lake motif and needs no external assets.
export const landscape = `<svg class="lake" viewBox="0 0 800 318" preserveAspectRatio="xMidYMid slice" aria-hidden="true">
  <defs>
    <linearGradient id="dawn" x2="0" y2="1">
      <stop stop-color="var(--sky)"/><stop offset=".63" stop-color="var(--horizon)"/>
      <stop offset="1" stop-color="var(--water)"/>
    </linearGradient>
    <linearGradient id="shoreMist">
      <stop stop-color="var(--veil)"/><stop offset=".24" stop-color="var(--veil)" stop-opacity=".96"/>
      <stop offset=".54" stop-color="var(--veil)" stop-opacity=".26"/><stop offset=".84" stop-color="var(--veil)" stop-opacity="0"/>
    </linearGradient>
    <radialGradient id="glow">
      <stop stop-color="var(--sun)" stop-opacity=".55"/><stop offset="1" stop-color="var(--sun)" stop-opacity="0"/>
    </radialGradient>
    <path id="fir" d="M0 0L-4 12L-2 11L-7 22L-3 20L-10 31L-2 29V34H2V29L10 31L4 20L7 22L2 11L4 12Z"/>
  </defs>
  <rect width="800" height="318" fill="url(#dawn)"/>
  <circle cx="427" cy="95" r="112" fill="url(#glow)"/>
  <circle cx="427" cy="95" r="38" fill="var(--sun)"/>
  <g fill="var(--cloud)" opacity=".65">
    <path d="M273 71q25-3 26-8q23-14 50 0q49 4 73 11H270Z"/>
    <path d="M446 112q40-6 49-12q25-12 58 1l48 12H441Z"/>
    <path d="M599 52q42-4 57-14q32-18 60 0l55 11Z"/>
  </g>
  <path fill="var(--far)" d="M119 112l113-42 44 23 20-6 64 32 19-6 60 30 46-17 19 4 112-54 55 10L800 39V222H119Z"/>
  <path fill="var(--ridge)" opacity=".65" d="M171 110l49-23 62 24 30-6 86 44 38 10 46-5 48-27 46-5 75-35 46 13 103-30v142H171Z"/>
  <path fill="var(--ridge)" d="M120 90l87 19 32 29 81 16 72 29 49 10 69-17 110-44 62 11 57-29 61-8v96H120Z"/>
  <path fill="var(--water)" d="M0 196H800V318H0Z"/>
  <path fill="var(--horizon)" opacity=".52" d="M0 196H800l-29 9-254 6 124 6-241 9-73-10-135-3Z"/>
  <g class="ripples" fill="none" stroke="var(--cloud)" stroke-linecap="round" stroke-width="2" opacity=".83">
    <path d="M397 202h57m-48 5h39m-68 6h62m-28 6h48m-94 8h43m14 0h16m-35 8h53m-87 13h85m-64 11h32m13-19h57m-25 26h73M293 218h61m-25 22h33M484 210h122m-67 7h51"/>
  </g>
  <g fill="var(--near)">
    <path d="M800 127l-142 73-48 6-73 29-49 32-120 51h432Z"/>
    <path d="M0 126l167 26 107 52 31 2 98 25-163 2 72 17 115 68H0Z"/>
    <use href="#fir" transform="translate(336 171) scale(1.6)"/>
    <use href="#fir" transform="translate(358 192)"/>
    <use href="#fir" transform="translate(321 165) scale(1.8)"/>
    <use href="#fir" transform="translate(778 94) scale(2.36)"/>
    <use href="#fir" transform="translate(750 125) scale(1.45)"/>
    <use href="#fir" transform="translate(734 121) scale(2.1)"/>
    <use href="#fir" transform="translate(709 137) scale(1.6)"/>
  </g>
  <path fill="var(--pine)" d="M800 206l-75 14-63 38-33 7-51 25-74 5-78 23h374Z"/>
  <g fill="none" stroke="var(--pine)" stroke-width="2" stroke-linecap="round">
    <path d="M339 53q6-2 11 4q3-6 11-6m-5-11q3-1 7 2q2-4 7-4m86 24q4-1 7 3q2-4 8-5"/>
  </g>
  <rect width="800" height="318" fill="url(#shoreMist)"/>
</svg>`;
