"""Ollama streaming description generation."""
import urllib.request
import json
import re
from request_log import request as logged_request

SYSTEM = """Ты автор увлекательных образовательных VR-экскурсий для школьников 12–17 лет.
Пиши по-русски, связным живым научно-популярным языком. Соблюдай заданный пользователем ориентир длины текста.
Объясни, что представляет собой предмет или явление, как оно устроено и работает,
почему важно, приведи понятные аналогии, ключевые научные факты и интересные примеры.
Адаптируй содержание к теме: история, биология, техника, искусство, космос и другие области.
Расшифровывай термины. Не выдумывай факты и детали изображения, не выдавай догадки за факты.
Без заголовков, Markdown, списков, служебных комментариев и опасных инструкций.
Только готовый текст для чтения или озвучивания, разделенный на абзацы."""

def generate(url, model, title, topic, emit, system_prompt=SYSTEM, target_length=2000):
    prompt = f"Название: {title}\nТема и пожелания автора: {topic}\nНапиши около {target_length} символов с пробелами. Раскрой тему в пределах этой длины, без повторов и лишних вступлений."
    emit("status", "Генерация описания…")
    payload = {"model": model, "stream": True, "keep_alive": "15m",
               "messages": [{"role":"system","content":system_prompt},{"role":"user","content":prompt}],
               "options":{"temperature":0.55,"num_ctx":max(4096, min(32768, target_length * 2 + len(system_prompt) + len(topic) + len(title) + 2048)), "num_predict":max(512, min(16000, target_length + 512))}}
    req = urllib.request.Request(url.rstrip("/")+"/api/chat",
             data=json.dumps(payload,ensure_ascii=False).encode(),
             headers={"Content-Type":"application/json"})
    pieces = []
    done = False
    emit("clear", None)
    with logged_request("Ollama",req.full_url,payload,context=title) as report:
        with urllib.request.urlopen(req,timeout=600) as response:
            report(getattr(response,'status',200))
            for line in response:
                if not line.strip():
                    continue
                item = json.loads(line)
                if item.get("error"):
                    raise RuntimeError(item["error"])
                piece = item.get("message",{}).get("content","")
                if piece:
                    pieces.append(piece)
                    emit("chunk",piece)
                if item.get("done"):
                    report(getattr(response,'status',200),{**item,'generated_text':''.join(pieces)})
                    done = True
                    break
        if not done:
            raise RuntimeError("Поток Ollama прерван")
    result = re.sub(r"<think>.*?</think>", "", "".join(pieces), flags=re.S|re.I).strip()
    result = re.sub(r"^\s*```(?:text|markdown)?\s*|\s*```\s*$","",result).strip()
    if not result or re.search(r"<think>|[\u3400-\u9fff]",result,re.I):
        raise RuntimeError("Ollama не вернула подходящий текст")
    return result



def panorama_topic(title, description, manual, automatic):
    if not automatic:
        return manual.strip()
    return "\n".join(part for part in (title.strip(), (description or "").strip()) if part)


def batch_generate(rows, generate_one, save_one, emit, cancelled):
    """Sequential jobs: keep successful results even if a later job fails."""
    saved = generated = failed = 0
    for index, row in enumerate(rows, 1):
        if cancelled():
            break
        emit("batch_progress", (index, len(rows), row["title"]))
        result = None
        try:
            result = generate_one(row)
            generated += 1
            emit("batch_draft", (row["id"], result))
            if cancelled():
                break
            if save_one is not None:
                updated = save_one(row, result)
                saved += 1
                emit("batch_saved", updated)
        except Exception as exc:
            failed += 1
            emit("batch_error", (row["id"], row["title"], str(exc)))
    return generated, saved, failed
