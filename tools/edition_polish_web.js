(() => {
  "use strict";
  if (document.documentElement.lang !== "pl") return;
  const messages = new Map(Object.entries(FHS_POLISH_TABLE));
  const format = /%(?:[-+ #0]*\d*(?:\.\d+)?(?:hh|ll|[hlzjt])?[sduifxX])/g;
  const escapeRegex = text => text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
  const patterns = [];
  const rendered = new WeakMap();
  for (const [source, target] of messages) {
    if (!source.match(format)) continue;
    const parts = source.split(format);
    if (!parts.some(part => /[A-Za-z]{3}/.test(part))) continue;
    const captures = source.match(format).map(code => /[duifxX]$/.test(code) ? "([+-]?[0-9.,]+)" : "(.+?)");
    const pattern = parts.map((part, i) => escapeRegex(part) + (captures[i] || "")).join("");
    patterns.push([new RegExp("^" + pattern + "$"), target]);
  }

  function translation(source) {
    const text = source.trim();
    if (!text) return source;
    let translated = messages.get(text);
    if (!translated) {
      for (const [pattern, target] of patterns) {
        const match = pattern.exec(text);
        if (!match) continue;
        let arg = 0;
        translated = target.replace(format, () => match[++arg]);
        break;
      }
    }
    const index = source.indexOf(text);
    return translated ? source.slice(0, index) + translated + source.slice(index + text.length) : source;
  }
  window.fhsLocale = translation;

  function localize(node) {
    if (node.nodeType === Node.TEXT_NODE) {
      if (!node.parentElement || node.parentElement.closest("script,style,pre,code,textarea,[contenteditable],.mono") ||
          node.parentElement.matches(".u1-spool-title")) return;
      if (rendered.get(node) === node.data) return;
      const text = translation(node.data);
      if (text !== node.data) {
        rendered.set(node, text);
        node.data = text;
      }
      return;
    }
    if (node.nodeType !== Node.ELEMENT_NODE) return;
    if (node.matches("script,style,pre,code,textarea,[contenteditable]")) return;
    for (const attribute of ["title", "aria-label", "placeholder", "alt"]) {
      if (!node.hasAttribute(attribute)) continue;
      const value = node.getAttribute(attribute);
      const translated = translation(value);
      if (value !== translated) node.setAttribute(attribute, translated);
    }
    for (const child of node.childNodes) localize(child);
  }

  const root = document.body;
  localize(root);
  new MutationObserver(changes => {
    for (const change of changes) {
      if (change.type === "characterData") localize(change.target);
      else for (const node of change.addedNodes) localize(node);
    }
  }).observe(root, {childList: true, characterData: true, subtree: true});
})();
