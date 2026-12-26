"use strict";
// Markdown to HTML for the read view. Everything from a page is escaped before it is put together.
const escapeHtml = s => s.replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));

function inline(text, link, picture) {
  const kept = [];
  const keep = html => "\u0000" + (kept.push(html) - 1) + "\u0000";
  let s = text.replace(/\u0000/g, "");
  s = s.replace(/(`+)([^`]|[^`][\s\S]*?[^`])\1(?!`)/g, (_, t, code) => keep("<code>" + escapeHtml(code) + "</code>"));
  s = s.replace(/!\[([^\]]*)\]\(([^)\s]+)\)/g, (_, alt, src) => keep(picture(src, alt)));
  s = s.replace(/\[\[([^\]\n]+)\]\]/g, (_, inner) => keep(link(inner)));
  s = s.replace(/\[([^\]]+)\]\((https?:\/\/[^)\s]+)\)/g, (_, label, url) => keep('<a data-url="' + escapeHtml(url) + '">' + escapeHtml(label) + "</a>"));
  s = s.replace(/https?:\/\/[^\s<>)\u0000]+/g, url => keep('<a data-url="' + escapeHtml(url) + '">' + escapeHtml(url) + "</a>"));
  s = escapeHtml(s)
    .replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>")
    .replace(/(^|[^*])\*([^*\s][^*]*)\*/g, "$1<em>$2</em>")
    .replace(/~~([^~]+)~~/g, "<del>$1</del>");
  return s.replace(/\u0000(\d+)\u0000/g, (_, i) => kept[+i]);
}

function markdown(source, link, picture) {
  const lines = source.split("\n");
  const out = [];
  const say = s => inline(s, link, picture);
  const cells = row => row.replace(/^\s*\||\|\s*$/g, "").split(/(?<!\\)\|/).map(c => say(c.trim().replace(/\\\|/g, "|")));
  const special = l => /^\s*$|^#{1,6} |^\s*(```|~~~)|^\s*>|^\s*([-*+]|\d+\.) |^\s*(-{3,}|\*{3,})\s*$|^\s*\|/.test(l);
  for (let i = 0; i < lines.length;) {
    const line = lines[i];
    let m;
    if (/^\s*$/.test(line)) { i++; }
    else if ((m = line.match(/^\s*(```|~~~)/))) {
      const code = [];
      for (i++; i < lines.length && !lines[i].trim().startsWith(m[1]); i++) code.push(lines[i]);
      i++;
      out.push("<pre><code>" + escapeHtml(code.join("\n")) + "</code></pre>");
    } else if ((m = line.match(/^(#{1,6}) (.*)/))) {
      out.push(`<h${m[1].length} data-line="${i + 1}">${say(m[2])}</h${m[1].length}>`);
      i++;
    } else if (/^\s*(-{3,}|\*{3,})\s*$/.test(line)) { out.push("<hr>"); i++; }
    else if (/^\s*>/.test(line)) {
      const quote = [];
      for (; i < lines.length && /^\s*>/.test(lines[i]); i++) quote.push(say(lines[i].replace(/^\s*> ?/, "")));
      out.push("<blockquote><p>" + quote.join("<br>") + "</p></blockquote>");
    } else if (/^\s*\|/.test(line) && /^\s*\|?[\s:|-]+\|[\s:|-]*$/.test(lines[i + 1] || "")) {
      const head = cells(line).map(c => "<th>" + c + "</th>").join("");
      const rows = [];
      for (i += 2; i < lines.length && /^\s*\|/.test(lines[i]); i++) rows.push("<tr>" + cells(lines[i]).map(c => "<td>" + c + "</td>").join("") + "</tr>");
      out.push(`<table><tr>${head}</tr>${rows.join("")}</table>`);
    } else if ((m = line.match(/^\s*([-*+]|\d+\.) /))) {
      const tag = /\d/.test(m[1]) ? "ol" : "ul";
      const items = [];
      for (; i < lines.length && /^\s*([-*+]|\d+\.) /.test(lines[i]); i++) {
        const depth = Math.floor(lines[i].match(/^\s*/)[0].length / 2);
        const body = lines[i].replace(/^\s*([-*+]|\d+\.) /, "");
        const task = body.match(/^\[([ xX])\] ?(.*)/);
        const style = depth ? ` style="margin-left:${depth * 1.5}em"` : "";
        items.push(task
          ? `<li class="task${task[1] === " " ? "" : " done"}"${style}><input type="checkbox" data-line="${i + 1}"${task[1] === " " ? "" : " checked"}>${say(task[2])}</li>`
          : `<li${style}>${say(body)}</li>`);
      }
      out.push(`<${tag}>${items.join("")}</${tag}>`);
    } else {
      const text = [say(line)];
      for (i++; i < lines.length && !special(lines[i]); i++) text.push(say(lines[i]));
      out.push("<p>" + text.join("<br>") + "</p>");
    }
  }
  return out.join("\n");
}
