from .index_store import load_index


def search(term, path="cache/index.json"):
    idx = load_index(path)
    return sorted(idx.get(term.lower(), []))
