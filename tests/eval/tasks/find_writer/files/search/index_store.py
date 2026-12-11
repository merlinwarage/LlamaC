import json
import os

VERSION = 3


def load_index(path):
    if not os.path.exists(path):
        return {}
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    if data.get("version") != VERSION:
        return {}
    return data["terms"]


def build_index(docs):
    terms = {}
    for doc_id, text in docs.items():
        for word in set(text.lower().split()):
            terms.setdefault(word, []).append(doc_id)
    return terms


def persist_index(terms, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump({"version": VERSION, "terms": terms}, f)
    os.replace(tmp, path)
