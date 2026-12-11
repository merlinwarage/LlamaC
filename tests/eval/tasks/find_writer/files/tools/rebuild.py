from search.index_store import build_index, persist_index
from search.settings import INDEX_FILE


def rebuild(docs):
    persist_index(build_index(docs), INDEX_FILE)
