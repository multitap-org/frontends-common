// The sidebar of piccolo's and piccoletto's pages, behind the "\u2630" of the
// bar on top, and the icon buttons that stay outside it: the touch pad and
// the full screen. During a game the bar hides and the same buttons sit over
// the picture, or under it on an upright phone when the touch pad leaves
// their row free. Mockup: piccolo-agents docs/mockups/web-sidebar (Andrés,
// 2026-12-18). The look is multitap-sidebar.css.
//
// The page has, empty: an element for the bar's icons, one for the game's
// (inside the stage; what it holds already, such as piccoletto's signal
// bars, stays before "\u2630"), and the <aside> with a <div class="ms-shade">
// right after it. It says what the sidebar shows (multitap_sidebar_show) and
// handles the clicks in it.

'use strict';

const MULTITAP_SIDEBAR_GAP = 8;   // px between the game's icons and the picture or the pad's buttons (the CSS's too)

const multitap_sidebar = {
  options: null,    // multitap_sidebar_start's
  open: false,
  title: '',        // the page shown: another one starts at its top
  html: '',         // the list's, as last drawn
  tabs: '[]',       // the tabs, as last drawn
};

function multitap_sidebar_svg(rects, cuts) {
  const draw = function (list) {
    return list.map(function (r) {
      return '<rect x="' + r[0] + '" y="' + r[1] + '" width="' + r[2] + '" height="' + r[3] + '"/>';
    }).join('');
  };
  return '<svg viewBox="0 0 16 16" width="16" height="16" shape-rendering="crispEdges" fill="currentColor" aria-hidden="true">' + draw(rects) +
         '<g fill="var(--bg)">' + draw(cuts) + '</g></svg>';
}

const MULTITAP_SIDEBAR_PAD_ICON = multitap_sidebar_svg([[1, 4, 14, 7], [0, 5, 16, 5], [0, 10, 4, 3], [12, 10, 4, 3]],
                                                       [[3, 7, 3, 1], [4, 6, 1, 3], [11, 6, 2, 2], [9, 8, 2, 2]]);
const MULTITAP_SIDEBAR_FULL_ICON = multitap_sidebar_svg([[1, 1, 5, 2], [1, 1, 2, 5], [10, 1, 5, 2], [13, 1, 2, 5],
                                                         [1, 13, 5, 2], [1, 10, 2, 5], [10, 13, 5, 2], [13, 10, 2, 5]], []);
// Drawn too, not the character "\u2630": each font puts that one at its own height.
const MULTITAP_SIDEBAR_MENU_ICON = multitap_sidebar_svg([[2, 3, 12, 2], [2, 7, 12, 2], [2, 11, 12, 2]], []);

function multitap_sidebar_icon(id, title, html, click) {
  const button = document.createElement('button');
  button.type = 'button';
  button.id = id;
  button.className = 'ms-icon';
  button.title = title;
  button.setAttribute('aria-label', title);
  button.innerHTML = html;
  if (click !== null) {
    button.addEventListener('click', click);
  }
  return button;
}

async function multitap_sidebar_fullscreen() {
  try {
    if (document.fullscreenElement) {
      await document.exitFullscreen();
    } else {
      await document.documentElement.requestFullscreen({ navigationUI: 'hide' });
    }
  } catch (error) {
    console.log('Full screen: ' + error.message);
  }
  document.getElementById('canvas').focus();   // the keys are the game's, not the button's
}

// --- the sidebar ----------------------------------------------------------------

function multitap_sidebar_set_open(open) {
  multitap_sidebar.open = open;
  document.getElementById(multitap_sidebar.options.sidebar).classList.toggle('closed', !open);
  document.getElementById('ms-open').setAttribute('aria-expanded', open ? 'true' : 'false');
}

// Over the page (a phone, or the touch pad is shown), not beside the picture.
function multitap_sidebar_is_over() {
  return getComputedStyle(document.getElementById(multitap_sidebar.options.sidebar)).position === 'absolute';
}

// Drawn again only when a tab or its label changes, so a press isn't lost.
function multitap_sidebar_draw_tabs(row, tabs, shown) {
  const signature = JSON.stringify(tabs);
  if (signature !== multitap_sidebar.tabs) {
    multitap_sidebar.tabs = signature;
    row.textContent = '';
    row.hidden = tabs.length === 0;
    for (const tab of tabs) {
      const button = document.createElement('button');
      button.type = 'button';
      button.setAttribute('role', 'tab');
      button.dataset.tab = tab.id;
      button.textContent = tab.label;
      row.appendChild(button);
    }
  }
  for (const button of row.children) {
    button.setAttribute('aria-selected', button.dataset.tab === shown ? 'true' : 'false');
  }
}

// What the sidebar shows:
//   title   its header's
//   back    "\u2039" before the title (the on_back option)
//   action  { label, act }: the one button above the list, with data-act (null: none)
//   tabs    [{ id, label }]: one above the list for each, with data-tab (left out: none)
//   tab     the id of the one shown
//   html    the list's items (null: the page draws them itself, in .ms-list)
//   footer  the line under the list
function multitap_sidebar_show(page) {
  const sidebar = document.getElementById(multitap_sidebar.options.sidebar);
  const list = sidebar.querySelector('.ms-list');
  // Typing in a field or picking from a list: not redrawn under the fingers.
  const focused = document.activeElement;
  if (page.title === multitap_sidebar.title && focused !== null && list.contains(focused) &&
      (focused.tagName === 'INPUT' || focused.tagName === 'SELECT')) {
    return;
  }
  sidebar.querySelector('.title').textContent = page.title;
  sidebar.querySelector('.back').hidden = !page.back;
  const action = sidebar.querySelector('.ms-action');
  action.hidden = page.action === null;
  if (page.action !== null) {
    action.firstChild.textContent = page.action.label;
    action.firstChild.dataset.act = page.action.act;
  }
  multitap_sidebar_draw_tabs(sidebar.querySelector('.ms-tabs'), page.tabs !== undefined ? page.tabs : [], page.tab);
  if (page.html === null) {
    multitap_sidebar.html = '';
  } else if (page.html !== multitap_sidebar.html) {
    multitap_sidebar.html = page.html;
    list.innerHTML = page.html;
  }
  sidebar.querySelector('footer').textContent = page.footer;
  if (page.title !== multitap_sidebar.title) {
    multitap_sidebar.title = page.title;
    list.scrollTop = 0;
  }
}

// The list is drawn again at the next multitap_sidebar_show, even if it says
// the same (a field the program didn't take goes back to its value).
function multitap_sidebar_forget() {
  multitap_sidebar.html = '';
}

// --- the icons during a game ------------------------------------------------------

// Under the picture when the screen is upright and no button of the touch pad
// is in their row, else over it. Only a change of layout moves them.
function multitap_sidebar_place_icons() {
  const icons = document.getElementById(multitap_sidebar.options.game_icons);
  let below = false;
  if (!icons.hidden && document.body.classList.contains('has-pad') && window.matchMedia('(orientation: portrait)').matches) {
    const stage = document.getElementById(multitap_sidebar.options.stage).getBoundingClientRect();
    const size = icons.getBoundingClientRect();
    const row = { left: stage.right - size.width - 2 * MULTITAP_SIDEBAR_GAP, right: stage.right,
                  top: stage.bottom, bottom: stage.bottom + size.height + 2 * MULTITAP_SIDEBAR_GAP };
    below = row.bottom <= window.innerHeight;
    for (const button of document.querySelectorAll('.pad-button, .dpad')) {
      const rect = button.getBoundingClientRect();
      if (rect.width > 0 && rect.left < row.right && rect.right > row.left && rect.top < row.bottom && rect.bottom > row.top) {
        below = false;
      }
    }
  }
  icons.classList.toggle('below', below);
}

// (multitap_page_game calls it: a game is played, or not.)
function multitap_sidebar_show_game_icons(shown) {
  const icons = document.getElementById(multitap_sidebar.options.game_icons);
  if (icons.hidden === !shown) {
    return;
  }
  icons.hidden = !shown;
  multitap_sidebar_place_icons();
}

// Before multitap_pad_start (it needs the pad's buttons). Options:
//   icons       the bar's element for the icons
//   game_icons  the game's, inside the stage
//   stage       the element with the picture
//   sidebar     the <aside>
//   observe     ids whose size changes may move the game's icons
//   on_open     the bar's "\u2630" when the sidebar is closed
//   on_close    "\u2630" when it's open, "\u00d7", a tap on the shade
//   on_back     "\u2039"
//   on_menu     the game's "\u2630" (the quick menu, or the page's small one)
// The pad's buttons are 'ms-pad' and 'ms-game-pad' (multitap_pad_start's
// toggle), the others 'ms-full', 'ms-game-full', 'ms-open' and 'ms-game-menu'.
function multitap_sidebar_start(options) {
  multitap_sidebar.options = options;
  const full = document.fullscreenEnabled === true;   // (an iPhone has no full screen for pages)
  const icons = document.getElementById(options.icons);
  icons.classList.add('ms-icons');
  icons.appendChild(multitap_sidebar_icon('ms-pad', 'Touch pad', MULTITAP_SIDEBAR_PAD_ICON, null));
  if (full) {
    icons.appendChild(multitap_sidebar_icon('ms-full', 'Full screen', MULTITAP_SIDEBAR_FULL_ICON, multitap_sidebar_fullscreen));
  }
  icons.appendChild(multitap_sidebar_icon('ms-open', 'Menu', MULTITAP_SIDEBAR_MENU_ICON, function () {
    if (multitap_sidebar.open) {
      options.on_close();
    } else {
      options.on_open();
    }
  }));

  const game = document.getElementById(options.game_icons);
  const own = game.firstChild;
  game.classList.add('ms-game-icons');
  game.insertBefore(multitap_sidebar_icon('ms-game-pad', 'Touch pad', MULTITAP_SIDEBAR_PAD_ICON, null), own);
  if (full) {
    game.insertBefore(multitap_sidebar_icon('ms-game-full', 'Full screen', MULTITAP_SIDEBAR_FULL_ICON, multitap_sidebar_fullscreen), own);
  }
  game.appendChild(multitap_sidebar_icon('ms-game-menu', 'Quick menu', MULTITAP_SIDEBAR_MENU_ICON, options.on_menu));

  const sidebar = document.getElementById(options.sidebar);
  sidebar.classList.add('ms-sidebar');
  sidebar.innerHTML = '<header><button type="button" class="back" title="Back" aria-label="Back">\u2039</button><span class="title"></span>' +
                      '<button type="button" class="close" title="Close" aria-label="Close">\u00d7</button></header>' +
                      '<div class="ms-action"><button type="button"></button></div><div class="ms-tabs" role="tablist" hidden></div><ul class="ms-list"></ul><footer></footer>';
  sidebar.querySelector('.back').addEventListener('click', options.on_back);
  sidebar.querySelector('.close').addEventListener('click', options.on_close);
  sidebar.nextElementSibling.addEventListener('click', options.on_close);
  multitap_sidebar_set_open(false);

  // (The icons themselves too: one more or fewer makes their row wider.)
  const observer = new ResizeObserver(multitap_sidebar_place_icons);
  observer.observe(game);
  for (const id of options.observe) {
    observer.observe(document.getElementById(id));
  }
}
