"""Verify the QuickDNS topic from a clean GitHub-hosted Chrome session."""
import json
import os
import re
import sys
from urllib.parse import parse_qs, urlsplit

from playwright.sync_api import sync_playwright

from login_4pda import EDIT, TOPIC

POST_ID = "146544664"
TOPIC_ID = "1131852"
TEXT = 'textarea[name="post"]'
EXE = re.compile(r'\[attachment="(\d+):QuickDNS\.exe"\]', re.I)
VERSION = re.compile(r'\[b\]QuickDNS (\d+\.\d+\.\d+)\[/b\] от \d{2}\.\d{2}\.\d{4}')
stage = "starting Chrome"


class Stop(Exception):
    pass


def require(condition, reason):
    if not condition:
        raise Stop(reason)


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
    if "captcha" in text or "капч" in text or "cloudflare" in text or "just a moment" in text:
        return f"HTTP {code}, challenge"
    if page.locator(f"#pb-{POST_ID}-r2").count():
        return f"HTTP {code}, topic visible"
    return f"HTTP {code}, topic unavailable"


def open_editor(page):
    progress("Opening the QuickDNS topic")
    response = page.goto(TOPIC, wait_until="domcontentloaded")
    safe_url(page.url)
    print("Forum session:", status(page, response))
    require(response and response.ok, "Forum denied access")
    require(page.locator(f"#pb-{POST_ID}-r2").count() == 1, "Topic unavailable or challenge page")
    print("Topic accessible (HTTP 200).")
    require(page.get_by_role("link", name="Выход", exact=True).count(), "Session not recognized by 4PDA")
    button = page.locator(EDIT)
    require(button.is_visible(), "Signed in but no edit access to the first post")
    progress("Signed in. Opening full editor for the first post")
    button.click()
    link = page.get_by_role("link", name="Полное редактирование", exact=True)
    params = parse_qs(urlsplit(link.get_attribute("href")).query)
    require(params.get("t") == [TOPIC_ID] and params.get("p") == [POST_ID], "Wrong edit target")
    link.click()
    text = page.locator(TEXT).input_value()
    safe_url(page.url)
    require(len(VERSION.findall(text)) == 1 and len(EXE.findall(text)) == 1, "Unexpected post format")
    file_id = EXE.search(text)[1]
    page.locator(f'.forum-attach-file[data-forum-attach-file-id="{file_id}"] '
                 '.file-item [title="QuickDNS.exe"]').first.wait_for(state="attached")
    require(page.locator('input[name="dosubmit"]').count() == 1, "Edit form unavailable")
    print(f"Authenticated editor verified. QuickDNS {VERSION.search(text)[1]} and EXE present.")
    return text


def main():
    raw = os.environ.pop("FORUM_SESSION", "")
    require(raw and not os.getenv("DEBUG") and not os.getenv("PWDEBUG"), "Missing session or unsafe debug mode")
    cookies = json.loads(raw)
    require(cookies and all(c["domain"].lstrip(".") == "4pda.to" for c in cookies), "Invalid forum session")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(channel="chrome")
        guest = browser.new_page(locale="ru-RU")
        progress("Checking public topic availability")
        resp = guest.goto(TOPIC, wait_until="domcontentloaded")
        print("Guest:", status(guest, resp))
        guest.close()
        context = browser.new_context(locale="ru-RU", service_workers="block")
        context.add_cookies(cookies)
        page = context.new_page()
        page.set_default_timeout(20000)
        open_editor(page)
        print("Read-only verification complete. No changes submitted.")
        browser.close()


if __name__ == "__main__":
    try:
        main()
    except Stop as exc:
        sys.exit(str(exc))
    except Exception as exc:
        # Never put browser errors, form values, URLs with tokens or session data in public logs.
        sys.exit(f"{type(exc).__name__} while {stage}. Check the session and forum layout.")
