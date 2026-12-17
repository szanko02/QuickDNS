"""Synchronize the existing QuickDNS post, with a read-only check by default."""
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path
from urllib.parse import parse_qs, urljoin, urlsplit

from playwright.sync_api import Error as BrowserError, TimeoutError as BrowserTimeout, sync_playwright

from forum_release import EXE, VERSION, Release, Stop, current_release, number, render, require
from login_4pda import EDIT, TOPIC

POST_ID = "146544664"
TOPIC_ID = "1131852"
TEXT = 'textarea[name="post"]'
stage = "starting Chrome"


def progress(message):
    global stage
    stage = message
    print(message, flush=True)


def safe_url(url):
    parsed = urlsplit(url)
    require(parsed.scheme == "https" and parsed.netloc == "4pda.to", "Unexpected forum origin")
    return parse_qs(parsed.query)


def status(page, response):
    code = response.status if response else 0
    text = page.locator("body").inner_text().lower()[:3000]
    if page.locator(f"#pb-{POST_ID}-r2").count():
        return f"HTTP {code}, topic visible"
    if "captcha" in text or "капч" in text or "cloudflare" in text or "just a moment" in text:
        return f"HTTP {code}, challenge"
    return f"HTTP {code}, topic unavailable"


def load_editor(page):
    progress("Opening the QuickDNS topic")
    response = page.goto(TOPIC, wait_until="domcontentloaded")
    safe_url(page.url)
    print("Forum session:", status(page, response))
    require(response and response.ok, "Forum denied access")
    require(page.locator(f"#pb-{POST_ID}-r2").count() == 1, "Topic unavailable or challenge page")
    require(page.get_by_role("link", name="Выход", exact=True).count(), "Session not recognized by 4PDA")
    button = page.locator(EDIT)
    require(button.is_visible(), "Signed in but no edit access to the first post")
    progress("Signed in. Opening full editor for the first post")
    # The edit button is also a regular URL. Following it avoids a race with
    # the popup menu initialization while the rest of the topic loads.
    href = urljoin(TOPIC, button.get_attribute("href") or "")
    safe_url(href)
    params = parse_qs(urlsplit(href).query)
    require(params.get("t") == [TOPIC_ID] and params.get("p") == [POST_ID], "Wrong edit target")
    progress("Waiting for the BBCode editor")
    response = page.goto(href, wait_until="domcontentloaded", referer=TOPIC)
    require(response and response.ok, "Editor not accessible")
    text = page.locator(TEXT).input_value()
    safe_url(page.url)
    require(len(VERSION.findall(text)) == 1 and len(EXE.findall(text)) == 1, "Unexpected post format")
    file_id = EXE.search(text)[1]
    progress("Waiting for attachment list and upload controls")
    row(page, file_id).locator('.file-item [title="QuickDNS.exe"]').first.wait_for(state="attached")
    page.get_by_role("button", name="ЗАГРУЗИТЬ", exact=True).wait_for(state="visible")
    page.locator('input[type="file"][multiple]').wait_for(state="visible")
    for action in ("Предварительный просмотр", "Отредактировать сообщение"):
        require(page.get_by_role("button", name=action, exact=True).count() == 1, "Edit form unavailable")
    print(f"Authenticated editor verified. QuickDNS {VERSION.search(text)[1]} and EXE present.")
    return text


def open_editor(page):
    # Only retry read-only navigation. Never replay a file upload, save or deletion.
    try:
        return load_editor(page)
    except BrowserTimeout:
        print(f"Timed out while {stage}. Reopening editor once.")
        safe_url(page.url)
        return load_editor(page)


def row(page, file_id):
    return page.locator(f'.forum-attach-file[data-forum-attach-file-id="{file_id}"]')


def published(page, file_id, version):
    safe_url(page.url)
    post = page.locator(f"#pb-{POST_ID}-r2")
    post.locator(f'a[href$="/dl/post/{file_id}/QuickDNS.exe"]').first.wait_for(state="attached")
    require(f"QuickDNS {version}" in post.inner_text(), "Published version could not be verified")


def save(page, expected):
    safe_url(page.url)
    require(page.locator(TEXT).input_value() == expected, "Editor text changed unexpectedly")
    page.get_by_role("button", name="Отредактировать сообщение", exact=True).click()
    published(page, EXE.search(expected)[1], VERSION.search(expected)[1])


EXE_ROWS = '.forum-attach-file[data-forum-attach-file-ext="exe"]'
DRAFT = "https://4pda.to/forum/index.php?act=zfw&f=1197"


def upload_exe(page, binary, old=None):
    existing = page.get_by_role("button", name="Вставить файл в пост").count()
    statuses = []

    def upload_status(response):
        if response.request.method == "POST":
            statuses.append(response.status)

    page.on("response", upload_status)
    selector = '.forum-attach-file:has([title="QuickDNS.exe"])'
    if old:
        selector += f':not([data-forum-attach-file-id="{old}"])'
    new_row = page.locator(selector)
    try:
        progress("Selecting file with the initialized upload control")
        with page.expect_file_chooser(timeout=6000) as pending:
            page.locator('input[type="file"][multiple]').click(force=True)
        pending.value.set_files(str(binary))
        progress("Waiting for forum to acknowledge upload")
        page.get_by_role("button", name="Вставить файл в пост").nth(existing).wait_for(timeout=25000)
    finally:
        page.remove_listener("response", upload_status)
        count = page.locator(".forum-attach-file").count()
        print(f"Forum POST statuses {statuses}, file rows {existing} -> {count}, matches {new_row.count()}")
    if not new_row.count() and old is None:
        new_row = page.get_by_role("button", name="Вставить файл в пост").locator("xpath=../..")
    new = new_row.get_attribute("data-forum-attach-file-id") or ""
    if not new.isdigit() or int(new) < 1:
        progress("Reading attachment ID from the forum insert button")
        field = page.locator(TEXT) if old else draft_form(page)
        previous = field.input_value()
        field.press("Control+End")
        new_row.get_by_role("button", name="Вставить файл в пост").click()
        ids = set(EXE.findall(field.input_value())) - {old}
        field.fill(previous)
        require(len(ids) == 1, "No unique inserted attachment")
        new = ids.pop()
    require(new.isdigit() and int(new) > 0 and new != old and (not old or row(page, old).count() == 1),
            "Could not identify new upload")
    return new


def remove_attachment(page, item):
    def confirm(dialog):
        if dialog.type == "confirm" and "удал" in dialog.message.lower():
            dialog.accept()
        else:
            dialog.dismiss()

    page.on("dialog", confirm)
    try:
        item.get_by_role("button", name="Удалить прикреплённый файл").click()
    finally:
        page.remove_listener("dialog", confirm)


def draft_form(page):
    query = safe_url(page.url)
    require(query.get("act") == ["zfw"] and query.get("f") == ["1197"]
            and not {"p", "t", "showtopic"}.intersection(query), "Not a new-topic draft")
    return page.locator('textarea[name="forum-template-field[2]"]')


def verify_preview_download(page, href, release):
    # Keep the draft open for cleanup if 4PDA returns a page instead of a download.
    reader = page.context.new_page()
    downloads = []
    reader.on("download", downloads.append)
    try:
        try:
            response = reader.goto(href, referer=page.url, wait_until="domcontentloaded", timeout=25000)
        except BrowserError as exc:
            if "ERR_ABORTED" not in str(exc) and "Download is starting" not in str(exc):
                raise
            response = None
        if response:
            print(f"Preview download HTTP {response.status}, content type "
                  f"{response.headers.get('content-type', '').split(';')[0][:50]}")
        if not downloads and (not response or response.ok):
            try:
                reader.wait_for_event("download", timeout=6000)
            except BrowserTimeout:
                pass
        if downloads:
            path = downloads[0].path()
            require(path and "sha256:" + hashlib.sha256(path.read_bytes()).hexdigest() == release.digest,
                    "Downloaded EXE SHA-256 mismatch")
            print("Draft download matches the verified GitHub EXE.")
        elif response and (response.status in (403, 404) or
                           (response.ok and response.headers.get("content-type", "").startswith("text/html"))):
            safe_url(reader.url)
            print("::warning::4PDA did not serve an EXE from the unsent draft. "
                  "Preview only; remote SHA-256 unverified.")
        else:
            raise Stop("No downloadable EXE returned for the unsent draft")
    finally:
        reader.close()


def preview_only(page, release, folder):
    original = open_editor(page)
    old = EXE.search(original)[1]
    require(VERSION.search(original)[1] == release.version, "Preview requires the current forum version")
    render(original, release, old)
    binary = folder / "QuickDNS.exe"
    require("sha256:" + hashlib.sha256(binary.read_bytes()).hexdigest() == release.digest,
            "EXE changed after verification")
    progress("Opening an isolated, unsent new-topic form")
    page.goto(DRAFT, wait_until="domcontentloaded", referer=TOPIC)
    field = draft_form(page)
    page.get_by_role("button", name="ЗАГРУЗИТЬ", exact=True).wait_for(state="visible")
    page.locator('input[type="file"][multiple]').wait_for(state="visible")
    title = page.locator('input[name="forum-template-field[0]"]')
    require(not field.input_value() and not title.input_value()
            and not page.get_by_role("button", name="Вставить файл в пост").count(),
            "Draft not empty")
    title.fill("QuickDNS [Windows]")
    page.locator('input[name="forum-template-field[1]"]').fill("Менеджер DNS для Windows")
    progress("Uploading the current release to the unsent draft")
    new = upload_exe(page, binary)
    require(new != old, "Existing attachment reused. Leaving it unchanged")
    try:
        # Keep every change in the draft. Never pass the live editor to a submit action.
        result = render(original, release, new)
        field.fill(result)
        progress("Rendering the draft preview")
        page.get_by_role("button", name="Предварительный просмотр", exact=True).click()
        page.get_by_text(f"Скачать QuickDNS {release.version} (Windows x64)", exact=True).first.wait_for()
        progress("Checking draft attachment and rendered text")
        require(draft_form(page).input_value() == result, "Preview text changed")
        row(page, new).wait_for(state="attached")
        link = page.locator(f'a[href$="/dl/post/{new}/QuickDNS.exe"]').first
        link.wait_for(state="visible")
        href = urljoin(page.url, link.get_attribute("href"))
        safe_url(href)
        require(EXE.findall(result) == [new] and release.changes in result, "Invalid replacement")
        print("Release notes, version and replacement EXE tag match the preview.")
        progress("Draft contains replacement attachment. Verifying downloaded SHA-256")
        verify_preview_download(page, href, release)
    finally:
        progress("Removing only the temporary draft attachment")
        draft_form(page).wait_for(state="attached")
        item = page.get_by_role("button", name="Удалить прикреплённый файл").locator("xpath=..")
        item.first.wait_for(state="attached")
        draft_form(page).fill("")
        require(item.count() == 1 and not row(page, old).count(), "Original file present in draft. Cleanup stopped")
        remove_attachment(page, item)
        page.get_by_role("button", name="Удалить прикреплённый файл").wait_for(state="hidden")
        print("Temporary draft attachment removed.")
        require(open_editor(page) == original, "Live post changed during preview")
        require(page.locator(EXE_ROWS).count() == 1, "Unexpected live attachments")
        print("Original post, attachment ID and version unchanged.")


def synchronize(page, release, folder, apply, backup, still_latest):
    original = open_editor(page)
    previous = VERSION.search(original)[1]
    old = EXE.search(original)[1]
    require(number(previous) <= number(release.version), "Forum is newer than GitHub")
    render(original, release, old)  # Validate the entire template before any upload.
    require(page.locator(EXE_ROWS).count() == 1, "Extra or missing EXE attachments require manual review")
    if previous == release.version or not apply:
        print("Current release already posted." if previous == release.version else "Dry run. No changes.")
        return
    require(still_latest(), "Latest release changed")
    binary = folder / "QuickDNS.exe"
    require("sha256:" + hashlib.sha256(binary.read_bytes()).hexdigest() == release.digest,
            "EXE changed after verification")
    backup(original)
    progress("Uploading verified EXE")
    new = upload_exe(page, binary, old)
    result = render(original, release, new)
    field = page.locator(TEXT)
    require(field.input_value() == original, "Post changed during upload")
    field.fill(result)
    page.get_by_role("button", name="Предварительный просмотр", exact=True).click()
    page.get_by_text(f"Скачать QuickDNS {release.version} (Windows x64)", exact=True).first.wait_for()
    row(page, new).wait_for(state="attached")
    require(still_latest(), "Release changed before save")
    progress("Saving the new version and checking the published post")
    save(page, result)
    saved = open_editor(page)
    require(saved == result, "Saved post differs from preview. Old attachment retained")
    if row(page, old).count():
        progress("Removing the superseded EXE after verifying the replacement")
        previous_row = row(page, old)
        require(previous_row.locator('.file-item [title="QuickDNS.exe"]').count() == 1,
                "Old EXE identity mismatch")
        remove_attachment(page, previous_row)
        row(page, old).wait_for(state="detached")
        require(row(page, new).count() == 1, "New upload missing during cleanup")
        save(page, result)
        require(not page.locator(f'#pb-{POST_ID}-r2 a[href$="/dl/post/{old}/QuickDNS.exe"]').count(),
                "Superseded link still present")
    print("Forum update verified.")


def encrypted_backup(text):
    progress("Encrypting original post")
    destination = Path(os.environ["RUNNER_TEMP"]) / "post.cms"
    certificate = destination.with_suffix(".pem")
    certificate.write_text(os.environ["BACKUP_CERT"], encoding="ascii")
    subprocess.run(["openssl", "cms", "-encrypt", "-binary", "-aes-256-cbc", "-outform", "DER",
                    "-out", str(destination), str(certificate)], input=text.encode("utf-8"),
                   stderr=subprocess.PIPE, check=True)


def main():
    raw = os.environ.pop("FORUM_SESSION", "")
    require(raw and not os.getenv("DEBUG") and not os.getenv("PWDEBUG"), "Missing session or unsafe debug mode")
    cookies = json.loads(raw)
    require(cookies and all(c["domain"].lstrip(".") == "4pda.to" for c in cookies), "Invalid forum session")
    folder = Path(os.environ["RUNNER_TEMP"]) / "quickdns-release"
    release = Release(**json.loads((folder / "release.json").read_text(encoding="utf-8")))
    require(os.environ["VERIFIED_TAG"] == "v" + release.version
            and os.environ["VERIFIED_DIGEST"] == release.digest, "Release changed during job")
    print(f"Verified QuickDNS {release.version}")
    apply = os.getenv("PUBLISH") == "true"
    with sync_playwright() as pw:
        browser = pw.chromium.launch(channel="chrome", headless=False)
        if not apply:
            guest = browser.new_page(locale="ru-RU")
            progress("Checking public topic availability")
            resp = guest.goto(TOPIC, wait_until="domcontentloaded")
            print("Guest:", status(guest, resp))
            guest.close()
        context = browser.new_context(locale="ru-RU", service_workers="block")
        context.add_cookies(cookies)
        page = context.new_page()
        page.set_default_timeout(20000)
        if os.getenv("DRAFT_PREVIEW") == "true":
            require(not apply, "Conflicting modes")
            preview_only(page, release, folder)
        else:
            synchronize(page, release, folder, apply, encrypted_backup,
                        lambda: current_release(release))
        browser.close()


if __name__ == "__main__":
    try:
        main()
    except Stop as exc:
        sys.exit(str(exc))
    except Exception as exc:
        # Never put browser errors, form values, URLs with tokens or session data in public logs.
        sys.exit(f"{type(exc).__name__} while {stage}. Check the session and forum layout.")
