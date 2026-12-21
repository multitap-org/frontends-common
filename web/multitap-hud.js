// The HUD of piccolo's and piccoletto's pages: a square with signal bars, one
// of the game's icons (multitap-sidebar.js), and a card that it shows and
// hides. The card is dragged anywhere on the page and goes into a corner when
// dropped near one; its place is kept per orientation. Mockup: piccolo-agents
// docs/mockups/piccoletto-hud (Andrés, 2026-12-18). The page says what the
// bars and the card show (multitap_hud_show).

'use strict';

const MULTITAP_HUD_MARGIN = 8;   // px between the card and the page's edges
const MULTITAP_HUD_SNAP = 24;    // px from a corner where the card goes into it

const multitap_hud = {
  options: null,   // multitap_hud_start's
  drag: null,      // { id, dx, dy }: the finger's offset in the card
  square: '',      // as last drawn
  card: '',
};

// Four bars, `bars` of them lit: 4 is good, 3 so so, fewer bad.
function multitap_hud_bars(bars) {
  let html = '<span class="sig ' + (bars >= 4 ? 'good' : (bars === 3 ? 'warn' : 'bad')) + '">';
  for (let i = 0; i < 4; i++) {
    html += '<i class="' + (i < bars ? 'on' : '') + '"></i>';
  }
  return html + '</span>';
}

// Frame times as a graph, for the card:
//   columns  [{ height (% of it), tone }], the oldest first; tone: 0 well, 1 late, 2 very late
//   label    what it covers; period: the dashed line's time, a third up ('': no line)
function multitap_hud_graph(graph) {
  let html = '<span class="graph' + (graph.period !== '' ? ' line' : '') + '">';
  for (const column of graph.columns) {
    html += '<i class="' + ['', 'warn', 'bad'][column.tone] + '" style="height:' + Number(column.height) + '%"></i>';
  }
  return html + '</span><span class="ln pair under"><span>' + multitap_sidebar_escape(graph.label) + '</span><span>' +
         (graph.period !== '' ? '- - ' + multitap_sidebar_escape(graph.period) : '') + '</span></span>';
}

function multitap_hud_key() {
  return multitap_hud.options.storage_key + (window.matchMedia('(orientation: portrait)').matches ? 'portrait' : 'landscape');
}

// The room the card can move in: the page less the margins, the card and the
// sidebar where it is beside the picture (over it, it covers the card too).
function multitap_hud_room() {
  const main = document.getElementById('main');
  const sidebar = document.getElementById('sidebar');
  const card = document.getElementById('hud');
  const beside = multitap_sidebar_is_over() ? 0 : sidebar.offsetWidth;
  return {
    width: Math.max(0, main.clientWidth - beside - card.offsetWidth - 2 * MULTITAP_HUD_MARGIN),
    height: Math.max(0, main.clientHeight - card.offsetHeight - 2 * MULTITAP_HUD_MARGIN),
  };
}

// The height its top edge can be put in, the card's own left out: a top kept
// as a share of it doesn't move when the card grows.
function multitap_hud_space() {
  return Math.max(0, document.getElementById('main').clientHeight - 2 * MULTITAP_HUD_MARGIN);
}

// The card grows down from its top edge, and goes up only as much as it must to
// stay on the page, never past its top (Andrés, 2026-12-21: "debe crecer siempre
// desde arriba hacia abajo a menos que no alcance abajo").
function multitap_hud_top(top, room_height) {
  return Math.max(0, Math.min(room_height, top));
}

// Where it was left: x a share (0..1) of the room across, top a share of the
// space down (so both follow the page's size, not the card's), and bottom when
// it was dropped on the bottom edge: it stays there and grows up. null: never moved.
function multitap_hud_saved_place() {
  try {
    const saved = JSON.parse(localStorage.getItem(multitap_hud_key()));
    if (saved !== null && typeof saved.x === 'number' && typeof saved.top === 'number') {
      return { x: Math.min(1, Math.max(0, saved.x)), top: Math.min(1, Math.max(0, saved.top)) * multitap_hud_space(),
               bottom: saved.bottom === true };
    }
    if (saved !== null && typeof saved.x === 'number' && typeof saved.y === 'number') {   // kept before 2026-12-21: y a share of the room
      const y = Math.min(1, Math.max(0, saved.y));
      return { x: Math.min(1, Math.max(0, saved.x)), top: y * multitap_hud_room().height, bottom: y === 1 };
    }
  } catch (error) {
    // Never moved, then.
  }
  return null;
}

function multitap_hud_move_to(x, y) {
  const card = document.getElementById('hud');
  card.style.left = (MULTITAP_HUD_MARGIN + x) + 'px';
  card.style.top = (MULTITAP_HUD_MARGIN + y) + 'px';
}

// Until it is moved it is at the picture's top left (the page's would be
// under a sideways pad's buttons), under the icons if it would reach them.
function multitap_hud_place() {
  if (document.getElementById('hud').hidden || multitap_hud.drag !== null) {
    return;
  }
  const place = multitap_hud_saved_place();
  const room = multitap_hud_room();
  if (place === null) {
    const stage = document.getElementById('stage');
    const x = Math.min(room.width, stage.offsetLeft);
    let y = stage.offsetTop;
    const main = document.getElementById('main').getBoundingClientRect();
    const icons = document.getElementById('hud-open').parentElement.getBoundingClientRect();
    if (MULTITAP_HUD_MARGIN + x + document.getElementById('hud').offsetWidth > icons.left - main.left) {
      y = Math.max(y, icons.bottom - main.top);
    }
    multitap_hud_move_to(x, multitap_hud_top(y, room.height));
  } else {
    multitap_hud_move_to(place.x * room.width, place.bottom ? room.height : multitap_hud_top(place.top, room.height));
  }
}

function multitap_hud_down(event) {
  const card = document.getElementById('hud');
  if (multitap_hud.drag !== null || (event.pointerType === 'mouse' && event.button !== 0)) {
    return;
  }
  const box = card.getBoundingClientRect();
  multitap_hud.drag = { id: event.pointerId, dx: event.clientX - box.left, dy: event.clientY - box.top };
  card.setPointerCapture(event.pointerId);
  card.classList.add('dragging');
  event.preventDefault();
}

// The card follows the finger, kept inside the page.
function multitap_hud_drag(event) {
  const drag = multitap_hud.drag;
  if (drag === null || drag.id !== event.pointerId) {
    return;
  }
  const main = document.getElementById('main').getBoundingClientRect();
  const room = multitap_hud_room();
  multitap_hud_move_to(Math.min(room.width, Math.max(0, event.clientX - drag.dx - main.left - MULTITAP_HUD_MARGIN)),
                       Math.min(room.height, Math.max(0, event.clientY - drag.dy - main.top - MULTITAP_HUD_MARGIN)));
  event.preventDefault();
}

function multitap_hud_near(at, room) {
  return at < MULTITAP_HUD_SNAP ? 0 : (room - at < MULTITAP_HUD_SNAP ? room : -1);
}

// Dropped: into a corner if it is close to one, then kept for this orientation.
function multitap_hud_up(event) {
  const drag = multitap_hud.drag;
  if (drag === null || drag.id !== event.pointerId) {
    return;
  }
  multitap_hud.drag = null;
  const card = document.getElementById('hud');
  card.classList.remove('dragging');
  const room = multitap_hud_room();
  let x = parseFloat(card.style.left) - MULTITAP_HUD_MARGIN;
  let y = parseFloat(card.style.top) - MULTITAP_HUD_MARGIN;
  const near_x = multitap_hud_near(x, room.width);
  const near_y = multitap_hud_near(y, room.height);
  if (near_x >= 0 && near_y >= 0) {
    x = near_x;
    y = near_y;
  }
  multitap_hud_move_to(x, y);
  const space = multitap_hud_space();
  try {
    localStorage.setItem(multitap_hud_key(), JSON.stringify({ x: room.width > 0 ? x / room.width : 0, top: space > 0 ? y / space : 0,
                                                             bottom: room.height > 0 && y >= room.height }));
  } catch (error) {
    // Not remembered.
  }
  document.getElementById('canvas').focus();
}

// What it shows now:
//   bars   the square's, 0..4 (null: no square, so no HUD)
//   shown  the card is up
//   trouble  a line of it isn't well: its edge turns amber (left out: no)
//   html   the card's, its lines (class "who" the first, "ln" the others,
//          with "pair" for a name and its number)
function multitap_hud_show(hud) {
  const square = document.getElementById('hud-open');
  const card = document.getElementById('hud');
  square.hidden = hud.bars === null;
  const shown = hud.bars !== null && hud.shown;
  const appeared = shown && card.hidden;
  card.hidden = !shown;
  if (hud.bars === null) {
    return;
  }
  const bars = multitap_hud_bars(hud.bars);
  if (bars !== multitap_hud.square) {
    multitap_hud.square = bars;
    square.innerHTML = bars;
  }
  card.classList.toggle('trouble', hud.trouble === true);
  square.classList.toggle('lit', shown);
  square.setAttribute('aria-pressed', shown ? 'true' : 'false');
  if (shown && hud.html !== multitap_hud.card) {
    multitap_hud.card = hud.html;
    card.innerHTML = hud.html;
  }
  if (appeared) {
    multitap_hud_place();
  }
}

// After multitap_sidebar_start. The page has an empty <div id="hud" hidden>
// in #main. Options:
//   title        the square's
//   storage_key  where the card's place is kept, before the orientation
//   on_toggle    the square was pressed
function multitap_hud_start(options) {
  multitap_hud.options = options;
  const menu = document.getElementById('ms-game-menu');
  const square = multitap_sidebar_icon('hud-open', options.title, '', function () {
    options.on_toggle();
    document.getElementById('canvas').focus();
  });
  square.hidden = true;
  menu.parentElement.insertBefore(square, menu);
  const card = document.getElementById('hud');
  card.addEventListener('pointerdown', multitap_hud_down);
  card.addEventListener('pointermove', multitap_hud_drag);
  card.addEventListener('pointerup', multitap_hud_up);
  card.addEventListener('pointercancel', multitap_hud_up);
  card.addEventListener('contextmenu', function (event) { event.preventDefault(); });
  // The page or the picture changes size (the pad, the sidebar, rotating), or the card's text does.
  const observer = new ResizeObserver(multitap_hud_place);
  observer.observe(document.getElementById('main'));
  observer.observe(document.getElementById('stage'));
  observer.observe(card);
}
