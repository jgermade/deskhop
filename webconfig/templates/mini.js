/* =============================================================================
 *  mini.js - adapted from jgermade/esp32-wifi-server (data/web/mini.js)
 *  Changes: no $http (the DeskHop has no network, see $hid below); the directive
 *  observer only looks at nodes that were added instead of the whole document,
 *  and skips subtrees marked data-no-directives (the editor redraws a lot);
 *  duplicate event attributes are detected per element; error handlers get $error.
 * ===========================================================================*/
const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => Array.from(root.querySelectorAll(selector));

Object.assign(Element.prototype, {
  attr(name, value) {
    if (arguments.length === 1) return this.getAttribute(name);
    if (value === null || value === undefined) this.removeAttribute(name);
    else this.setAttribute(name, value);
    return this;
  },
  on(event, handler, options) {
    this.addEventListener(event, handler, options);
    return this;
  },
});

const $logs = {
  colors: { info: '#e8eaef', success: '#7ee093', error: '#ff8a80' },
  log(msg, type = 'info') {
    console.log(`%c[${type}]`, `color: ${$logs.colors[type]}`, msg);
    const el = $('#log code');
    if (!el) return;
    const line = document.createElement('div');
    line.textContent = msg;
    line.style.color = $logs.colors[type] || $logs.colors.info;
    el.appendChild(line);
    el.parentElement.scrollTop = el.parentElement.scrollHeight;
  },
  info: msg => $logs.log(msg, 'info'),
  success: msg => $logs.log(msg, 'success'),
  error: msg => $logs.log(msg, 'error'),
};

const $directive = (() => {
  const directives = [];
  let counter = 0;

  const within = (root, test) => {
    if (root.nodeType !== 1 || root.closest('[data-no-directives]')) return [];
    const found = test(root) ? [root] : [];
    root.querySelectorAll('*').forEach(el => { if (test(el)) found.push(el); });
    return found;
  };

  const apply = root => {
    for (const d of directives)
      for (const el of within(root, d.test)) {
        if (el[d.key]) continue;
        el[d.key] = true;
        d.fn(el);
      }
  };

  new MutationObserver(mutations => {
    for (const m of mutations) m.addedNodes.forEach(apply);
  }).observe(document.documentElement, { childList: true, subtree: true });

  return (test, fn) => {
    directives.push({ key: Symbol(`directive${counter++}`), test, fn });
    apply(document.documentElement);
  };
})();

const eventModifiers = {
  prevent: event => event.preventDefault(),
  stop: event => event.stopPropagation(),
};

const compileHandler = src => new Function('$event', '$error', `return (${src})`);
const hasEventAttr = el => Array.from(el.attributes).some(a => a.name.startsWith('@'));

/* @event="..." with optional @event:start, :success, :error and :finally */
$directive(hasEventAttr, el => {
  const attrs = Array.from(el.attributes);
  const seen = new Set();

  for (const attr of attrs) {
    if (!attr.name.startsWith('@') || attr.name.includes(':')) continue;
    const [eventName, ...modifiers] = attr.name.slice(1).split('.');
    if (seen.has(eventName))
      throw new Error(`Event ${eventName} defined several times for this element.`);
    seen.add(eventName);

    const action = compileHandler(attr.value);
    const phases = {};
    for (const a of attrs) {
      const parts = a.name.split(':');
      if (parts[0] !== `@${eventName}`) continue;
      if (parts.length > 2) throw new Error(`Invalid event result handler attribute: ${a.name}`);
      if (parts.length === 2) phases[parts[1]] = compileHandler(a.value);
    }

    el.addEventListener(eventName, async event => {
      modifiers.forEach(mod => eventModifiers[mod]?.(event));
      phases.start?.call(el, event);
      try {
        await action.call(el, event);
        phases.success?.call(el, event);
      } catch (error) {
        if (!phases.error) { $logs.error(error.message || String(error)); throw error; }
        phases.error.call(el, event, error);
      } finally {
        phases.finally?.call(el, event);
      }
    });
  }
});

$directive(el => el.hasAttribute('@init'), el => el.dispatchEvent(new Event('init')));
