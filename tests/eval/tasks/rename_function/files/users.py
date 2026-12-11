USERS = {
    1: {"name": "Ada", "role": "admin"},
    2: {"name": "Grace", "role": "dev"},
    3: {"name": "Linus", "role": "dev"},
}


def get_usr(uid):
    """returns the user record or None"""
    return USERS.get(uid)


def names(role):
    return [u["name"] for uid, u in sorted(USERS.items()) if get_usr(uid)["role"] == role]
