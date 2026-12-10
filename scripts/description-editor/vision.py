"""Recognize panorama content through Yandex Cloud multimodal chat."""
import base64
import io
import json
import re
from urllib.parse import urljoin, urlsplit, quote
import urllib.request
from PIL import Image
import requests

URL = "https://ai.api.cloud.yandex.net/v1/chat/completions"
DEFAULT_FOLDER = "b1gveqvh0ktms1vf7r6s"
MODEL = "qwen3.6-35b-a3b"
PROMPT = """Рассмотри изображение целиком. Это может быть сферическая панорама.
Определи главную тему, видимые объекты и окружение. Не придумывай точное место,
имена, даты или виды, если их нельзя уверенно определить по изображению.
Ответь по-русски только JSON-объектом с двумя строковыми полями:
"title" — короткое название до 100 символов,
"description" — точное описание видимого на изображении в 2–4 предложениях, до 800 символов.
Без Markdown и служебных комментариев."""


def parse_result(content):
    if not isinstance(content, str):
        raise ValueError("Модель не вернула текст")
    content = re.sub(r"<think>.*?</think>", "", content, flags=re.S|re.I).strip()
    content = re.sub(r"^\s*```(?:json)?\s*|\s*```\s*$", "", content).strip()
    data = json.loads(content)
    if not isinstance(data, dict):
        raise ValueError("Ожидался JSON-объект")
    title, desc = data.get("title"), data.get("description")
    if not isinstance(title, str) or not isinstance(desc, str):
        raise ValueError("Модель не вернула название и описание")
    title, desc = " ".join(title.split()), desc.strip()
    if not title or not desc or len(title)>300 or len(desc)>4000:
        raise ValueError("Некорректное название или описание от модели")
    return title, desc


def load_panorama_jpeg(base, row):
    # Use only the existing preview; never download the full-size original.
    last = None
    for path in (row.get("preview"),):
        if not path or path == row.get("image"):
            continue
        try:
            url = urljoin(base.rstrip("/")+"/", quote(path, safe=":/%?=&"))
            if urlsplit(url).scheme != "https":
                raise ValueError("Требуется HTTPS для изображения")
            req = urllib.request.Request(url, headers={"User-Agent":"MiniVR-Editor/1.0"})
            with urllib.request.urlopen(req, timeout=45) as resp:
                if urlsplit(resp.geturl()).scheme != "https":
                    raise ValueError("Небезопасное перенаправление")
                raw = resp.read(8*1024*1024+1)
            if len(raw)>64*1024*1024:
                raise ValueError("Изображение слишком большое")
            with Image.open(io.BytesIO(raw)) as im:
                im.thumbnail((1536,1536), Image.Resampling.LANCZOS)
                buf = io.BytesIO()
                im.convert("RGB").save(buf, format="JPEG", quality=88)
                return buf.getvalue()
        except Exception as exc:
            last = exc
    raise RuntimeError("Не удалось загрузить миниатюру панорамы. Создайте превью на сайте.") from last


def recognize(jpeg, key, folder):
    payload = {
        "model": f"gpt://{folder}/{MODEL}",
        "messages": [{"role":"user","content":[
            {"type":"text","text":PROMPT},
            {"type":"image_url","image_url":{"url":"data:image/jpeg;base64,"+base64.b64encode(jpeg).decode("ascii")}}
        ]}],
        "temperature":0.2
    }
    response = requests.post(URL, headers={"Authorization":"Api-Key "+key,
        "OpenAI-Project":folder,"Content-Type":"application/json"},
        json=payload, timeout=(15,180), allow_redirects=False)
    if response.status_code != 200:
        raise RuntimeError(f"Yandex Vision HTTP {response.status_code}. Проверьте ключ, каталог и доступ к модели.")
    data = response.json()
    if not data.get("choices"):
        raise RuntimeError("Yandex Vision не вернул результат")
    title, desc = parse_result(data["choices"][0]["message"]["content"])
    usage = data.get("usage") or {}
    return title, desc, usage.get("prompt_tokens"), usage.get("completion_tokens")
