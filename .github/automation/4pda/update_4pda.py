"""Synchronize the existing QuickDNS post, with a read-only check by default."""
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path
from urllib.parse import parse_qs, urljoin, urlsplit

from playwright.sync_api import TimeoutError as BrowserTimeout, sync_playwright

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
    page.locator('input[type="file"][multiple]').wait_for(state="attached")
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


def synchronize(page, release, folder, apply, backup, still_latest):
    original = open_editor(page)
    previous = VERSION.search(original)[1]
    old = EXE.search(original)[1]
    require(number(previous) <= number(release.version), "Forum is newer than GitHub")
    render(original, release, old)  # Validate the entire template before any upload.
    exe_rows = '.forum-attach-file[data-forum-attach-file-ext="exe"]'
    require(page.locator(exe_rows).count() == 1, "Extra or missing EXE attachments require manual review")
    if previous == release.version or not apply:
        print("Current release already posted." if previous == release.version else "Dry run. No changes.")
        return
    require(still_latest(), "Latest release changed")
    binary = folder / "QuickDNS.exe"
    require("sha256:" + hashlib.sha256(binary.read_bytes()).hexdigest() == release.digest,
            "EXE changed after verification")
    backup(original)
    progress("Uploading verified EXE")
    page.locator('input[type="file"][multiple]').set_input_files(str(binary))
    new_row = page.locator(exe_rows + f':not([data-forum-attach-file-id="{old}"])')
    new_row.locator('.file-item [title="QuickDNS.exe"]').first.wait_for(state="visible", timeout=60000)
    new = new_row.get_attribute("data-forum-attach-file-id") or ""
    require(new.isdigit() and int(new) > 0 and new != old and row(page, old).count() == 1,
            "Could not identify new upload")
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
        page.once("dialog", lambda dialog: dialog.accept() if dialog.type == "confirm" and
                  "удал" in dialog.message.lower() else dialog.dismiss())
        previous_row.get_by_role("button", name="Удалить прикреплённый файл").click()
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
