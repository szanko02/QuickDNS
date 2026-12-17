"""Interactive, one-time setup. Never run this script in CI."""
import json
import os
import subprocess
import sys
import time
from urllib.parse import urlsplit

from playwright.sync_api import sync_playwright, Error

REPO = "szanko02/QuickDNS"
ENV = "forum-4pda"
TOPIC = "https://4pda.to/forum/index.php?showtopic=1131852"
EDIT = "#edit-but-146544664"


def github(*args, data=None):
    return subprocess.run(["gh", *args], input=data, capture_output=True, check=True).stdout


def main():
    if os.getenv("CI") or os.getenv("DEBUG") or os.getenv("PWDEBUG"):
        sys.exit("Run locally without debug logging.")
    api = f"repos/{REPO}/environments/{ENV}"
    policy = json.loads(github("api", api))["deployment_branch_policy"]
    rules = json.loads(github("api", api + "/deployment-branch-policies"))
    if (not policy or not policy["custom_branch_policies"] or rules["total_count"] != 1
            or [(r["type"], r["name"]) for r in rules["branch_policies"]] != [("branch", "main")]):
        sys.exit("Expected a GitHub environment restricted to branch main.")

    print(f"Sign in manually to 4PDA. Only this fresh session will be sent to {REPO} / {ENV}.", flush=True)
    with sync_playwright() as pw:
        browser = pw.chromium.launch(channel="chrome", headless=False)
        context = browser.new_context(locale="ru-RU")
        page = context.new_page()
        page.goto(TOPIC, wait_until="domcontentloaded", timeout=60000)
        print("Browser opened. After sign-in, return to the QuickDNS topic.", flush=True)
        deadline = time.monotonic() + 1200
        while time.monotonic() < deadline and browser.is_connected():
            for current in context.pages:
                url = urlsplit(current.url)
                if url.scheme != "https" or url.netloc != "4pda.to":
                    continue
                try:
                    if current.locator(EDIT).is_visible():
                        cookies = [c for c in context.cookies(TOPIC)
                                   if c["domain"].lstrip(".") == "4pda.to"]
                        if not cookies:
                            sys.exit("No forum session.")
                        github("secret", "set", "FORUM_SESSION", "--repo", REPO, "--env", ENV,
                               data=json.dumps(cookies, separators=(",", ":")).encode())
                        print("Session stored. Run the read-only GitHub Actions check.", flush=True)
                        return
                except Error:
                    continue
            if not context.pages:
                break
            context.pages[0].wait_for_timeout(1200)
        sys.exit("No editable QuickDNS post detected. No new session saved.")


if __name__ == "__main__":
    try:
        main()
    except (Error, subprocess.CalledProcessError, OSError):
        sys.exit("Login setup failed. Check Chrome, the forum and gh authentication.")
