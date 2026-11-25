// Password visibility is local to each field and lasts only on the current page.
(() => {
  const seen = new WeakSet();
  let nextId = 0;
  function enhance(input) {
    if (!input.isConnected || seen.has(input)) return;
    seen.add(input);
    if (!input.id) {
      let id;
      do { id = 'bz-password-' + (++nextId); } while (document.getElementById(id));
      input.id = id;
    }
    const label = document.createElement('label');
    label.className = 'bz-password-toggle';
    const toggle = document.createElement('input');
    toggle.type = 'checkbox';
    toggle.setAttribute('aria-controls', input.id);
    label.append(toggle, document.createTextNode(' ' + (window.bzText?.('Show password') || 'Show password')));
    (input.closest('label') || input).after(label);
    toggle.addEventListener('change', () => { input.type = toggle.checked ? 'text' : 'password'; });
  }
  function scan(root) {
    if (root.matches?.('input[type="password"]')) enhance(root);
    root.querySelectorAll?.('input[type="password"]').forEach(enhance);
  }
  function mask(root) {
    for (const toggle of root.querySelectorAll('.bz-password-toggle input:checked')) {
      toggle.checked = false;
      const input = document.getElementById(toggle.getAttribute('aria-controls'));
      if (input) input.type = 'password';
    }
  }
  function start() {
    scan(document);
    new MutationObserver(records => {
      for (const record of records) for (const node of record.addedNodes) if (node.nodeType === 1) scan(node);
    }).observe(document.body, {childList:true, subtree:true});
    document.addEventListener('reset', event => mask(event.target));
    window.addEventListener('pagehide', () => mask(document));
  }
  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', start, {once:true});
  else start();
})();
