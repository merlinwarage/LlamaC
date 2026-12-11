import users


def line(uid):
    u = users.get_usr(uid)
    return f"{u['name']} ({u['role']})"


if __name__ == "__main__":
    print(line(2))
    print(", ".join(users.names("dev")))
