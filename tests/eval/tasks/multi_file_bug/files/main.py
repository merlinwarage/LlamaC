from cart import Cart
from pricing import apply_discount

if __name__ == "__main__":
    c = Cart()
    c.add("notebook", 12.5, 2)
    c.add("pen", 2.5, 10)
    print(f"Total: {apply_discount(c.total(), 25):.2f}")
