"""Offline release and browser tests. No credentials or live forum requests."""
import contextlib
import io
import hashlib
import html
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.parse import urlsplit

from playwright.sync_api import sync_playwright

from forum_release import EXE, ROOT, VERSION, Release, Stop, notes, prepare, render, verify
from update_4pda import DRAFT, preview_only, EDIT, POST_ID, TOPIC, TOPIC_ID, synchronize

INITIAL = f"""[attachment="1:icon.png"] [b]QuickDNS 1.0.0[/b] от 01.01.2026
Manual text, including 1.0.0 and [attachment="2:screen.png"]
[spoiler=Что изменилось в 1.0.0]First[/spoiler]
[b]Скачать QuickDNS 1.0.0 (Windows x64)[/b]
[attachment="3:QuickDNS.exe"]
[url="{ROOT}v1.0.0/QuickDNS.exe"]EXE[/url]
[url="{ROOT}v1.0.0/QuickDNS-v1.0.0-Portable.zip"]ZIP[/url]
[url="{ROOT}v1.0.0/QuickDNS.exe.sha256"]SHA[/url]
Other manual text"""
DATA = b"MZtest"
HASH = hashlib.sha256(DATA).hexdigest()
NEXT = Release("1.0.1", "02.01.2026", "• Обновление", "sha256:" + HASH)


class ReleaseTests(unittest.TestCase):
    def test_preservation(self):
        changed = render(INITIAL, NEXT, "4")
        self.assertIn(INITIAL.splitlines()[1], changed)
        self.assertIn("Other manual text", changed)
        self.assertIn("QuickDNS-v1.0.1-Portable.zip", changed)
        self.assertEqual(changed.count("v1.0.1/"), 3)
        self.assertEqual(EXE.findall(changed), ["4"])
        self.assertIn(NEXT.changes, changed)

    def test_bad_template(self):
        for bad in [INITIAL * 2, INITIAL.replace("Portable", "portable"),
                    INITIAL.replace("Что изменилось", "Другое"), INITIAL.replace("1.0.0", "1.1.0")]:
            with self.assertRaises(Stop):
                render(bad, NEXT, "4")

    def test_integrity(self):
        verify(DATA, HASH, NEXT.digest)
        for args in [(b"MZother", HASH, NEXT.digest), (DATA, "bad", NEXT.digest), (DATA, HASH, "bad")]:
            with self.assertRaises(Stop):
                verify(*args)

    def test_skip(self):
        for tag, draft, pre in [("v1.2.3-beta", False, False), ("v1.2.3", True, False),
                                ("v1.2.3", False, True), ("v1.2.4", False, False)]:
            data = dict(tag_name=tag, draft=draft, prerelease=pre)
            self.assertIsNone(prepare(data, None, "v1.2.3"))

    def test_notes(self):
        prefix = "### QuickDNS v1.2.3 - DNS\n- Ignore\n---\n### QuickDNS v1.2.3 — Тест\n"
        self.assertEqual(notes(prefix + "- **Текст**\n[link](url)", "1.2.3"), "• Текст")
        for bad in ["- [/spoiler]", "- https://example.com", ""]:
            with self.assertRaises(Stop):
                notes(prefix + bad, "1.2.3")


class BrowserTest(unittest.TestCase):
    def test_end_to_end_and_retry(self):
        # A tiny replica of the controls used by the updater. Intercept every request.
        saved = [INITIAL]
        backups = []
        removed = []
        draft_removed = []

        def serve(route):
            request = route.request
            url = urlsplit(request.url)
            if request.url == TOPIC:
                attachment = EXE.search(saved[-1])[1]
                page = f"""<a href="#">Выход</a>
                <div id="pb-{POST_ID}-r2">QuickDNS {VERSION.search(saved[-1])[1]}
                <a href="/forum/dl/post/{attachment}/QuickDNS.exe">EXE</a></div>
                <a id="{EDIT[1:]}" href="/edit?t={TOPIC_ID}&p={POST_ID}">Изменить</a>
                <a href="/edit?t={TOPIC_ID}&p={POST_ID}">Полное редактирование</a>"""
            elif request.url == DRAFT:
                page = """<input name="forum-template-field[0]"><input name="forum-template-field[1]">
                <textarea name="forum-template-field[2]"></textarea>
                <input type="file" aria-label="ЗАГРУЗИТЬ" multiple onchange="let d=document.querySelector('div');d.hidden=false;d.className='forum-attach-file'">
                <button onclick="document.querySelector('section').hidden=false">Предварительный просмотр</button>
                <section hidden><b>Скачать QuickDNS 1.0.0 (Windows x64)</b>
                <a href="/forum/dl/post/7/QuickDNS.exe">QuickDNS.exe</a></section>
                <div hidden class="pending" data-forum-attach-file-id="7" data-forum-attach-file-ext="exe">
                <div class="file-item"><span title="QuickDNS.exe">QuickDNS.exe</span></div>
                <button>Вставить файл в пост</button><button onclick="fetch('/discard').then(()=>this.parentElement.remove())">Удалить прикреплённый файл</button></div>"""
            elif url.path == "/forum/dl/post/7/QuickDNS.exe":
                return route.fulfill(body=DATA, content_type="application/octet-stream",
                                     headers={"Content-Disposition": "attachment; filename=QuickDNS.exe"})
            elif url.path == "/discard":
                draft_removed.append(True)
                page = "ok"
            elif url.path == "/edit":
                page = f"""<meta charset="utf-8"><textarea name="post">{html.escape(saved[-1])}</textarea>
                <input type="file" aria-label="ЗАГРУЗИТЬ" multiple onchange="add(4)">
                <button onclick="document.querySelector('p').hidden=false">Предварительный просмотр</button>
                <p hidden>Скачать QuickDNS 1.0.1 (Windows x64)</p>
                <input type="submit" name="dosubmit" value="Отредактировать сообщение"
                onclick="fetch('/save',{{method:'POST',body:document.querySelector('textarea').value}}).then(()=>location.href='{TOPIC}')">
                <script>
                function add(id) {{
                  let div=document.createElement('div')
                  div.className='forum-attach-file'
                  div.setAttribute('data-forum-attach-file-ext','exe')
                  div.setAttribute('data-forum-attach-file-id',id)
                  div.innerHTML='<div class="file-item"><span title="QuickDNS.exe">EXE</span></div><button>Удалить прикреплённый файл</button><button>Вставить файл в пост</button>'
                  div.querySelector('button').onclick=()=>{{if(confirm('Удалить?')){{fetch('/delete/'+id);div.remove()}}}}
                  document.body.append(div)
                }}
                if(!{len(removed)})add(3)
                if({len(saved)}>1)add(4)
                </script>"""
            elif url.path == "/save":
                saved.append(request.post_data)
                page = "ok"
            elif url.path.startswith("/delete/"):
                removed.append((url.path, len(saved)))
                page = "ok"
            else:
                return route.abort()
            route.fulfill(content_type="text/html; charset=utf-8", body=page)

        with TemporaryDirectory() as work, sync_playwright() as pw:
            folder = Path(work)
            (folder / "QuickDNS.exe").write_bytes(DATA)
            browser = pw.chromium.launch(channel="chrome")
            context = browser.new_context()
            page = context.new_page()
            context.route("**/*", serve)
            page.set_default_timeout(4000)
            same = Release("1.0.0", "01.01.2026", NEXT.changes, NEXT.digest)
            with contextlib.redirect_stdout(io.StringIO()) as log:
                preview_only(page, same, folder)
            self.assertIn("Draft download matches", log.getvalue())
            self.assertEqual(draft_removed, [True])
            self.assertEqual(saved, [INITIAL])
            self.assertEqual(removed, [])
            for apply in [False, True, True]:
                with contextlib.redirect_stdout(io.StringIO()):
                    synchronize(page, NEXT, folder, apply, backups.append, lambda: True)
                if not apply:
                    self.assertEqual(saved, [INITIAL])
            browser.close()
        self.assertEqual(backups, [INITIAL])
        self.assertEqual(removed, [("/delete/3", 2)])
        self.assertEqual(saved, [INITIAL, render(INITIAL, NEXT, "4"), render(INITIAL, NEXT, "4")])
