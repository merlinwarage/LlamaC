from search.index_store import load_index


def term_count(path):
    return len(load_index(path))
