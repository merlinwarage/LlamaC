import argparse
import collections
import re


def top_words(text, n=3):
    words = re.findall(r"[a-z]+", text.lower())
    return collections.Counter(words).most_common(n)


def main():
    ap = argparse.ArgumentParser(description="most frequent words of a text file")
    ap.add_argument("file")
    a = ap.parse_args()
    with open(a.file, encoding="utf-8") as f:
        text = f.read()
    for word, count in top_words(text):
        print(f"{word} {count}")


if __name__ == "__main__":
    main()
