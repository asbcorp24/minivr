"""Shared login for the desktop description and tour audio editors."""
from html.parser import HTMLParser
from urllib.parse import urljoin, urlsplit

class LoginForm(HTMLParser):
    def __init__(self):
        super().__init__()
        self.csrf = None
    def handle_starttag(self, tag, attrs):
        fields = dict(attrs)
        if tag == "input" and fields.get("name") == "csrf":
            self.csrf = fields.get("value")

def login_admin(session, base, user, password):
    url = base.rstrip("/") + "/login.php"
    if urlsplit(url).scheme != "https":
        raise RuntimeError("Используйте HTTPS для входа.")
    page = session.get(url, timeout=30, allow_redirects=False)
    if page.status_code != 200:
        raise RuntimeError(f"Не удалось открыть страницу входа: HTTP {page.status_code}")
    form = LoginForm()
    form.feed(page.text)
    if not form.csrf:
        raise RuntimeError("На странице входа не найден защитный токен. Проверьте адрес сайта.")
    result = session.post(url, data={"user": user.strip(), "pass": password, "csrf": form.csrf},
                          timeout=30, allow_redirects=False)
    if result.status_code == 200:
        raise RuntimeError("Неверный логин или пароль либо превышено число попыток входа.")
    if result.status_code not in (302, 303):
        raise RuntimeError(f"Ошибка входа: HTTP {result.status_code}")
    target = urlsplit(urljoin(url, result.headers.get("Location", "")))
    origin = urlsplit(url)
    if (target.scheme, target.netloc) != (origin.scheme, origin.netloc) or target.path != "/account.php":
        raise RuntimeError("Сервер вернул неожиданный адрес после входа.")
    # The subsequent admin API request checks the current role and returns its own CSRF token.
