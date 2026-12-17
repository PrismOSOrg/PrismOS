interface IShape {
    int Scale { get; }
    int ScaledArea();
}

abstract class Shape : IShape {
    protected int scale;

    protected Shape(int scale) {
        this.scale = scale;
    }

    public int Scale { get { return this.scale; } }

    public abstract int Area();

    public int ScaledArea() {
        return this.Area() * this.scale;
    }
}

class Rectangle : Shape {
    public int Width { get; private set; }
    public int Height { get; private set; }
    public static int Created { get; private set; }

    public Rectangle(int width, int height) : base(2) {
        this.Width = width;
        this.Height = height;
        Rectangle.Created = Rectangle.Created + 1;
    }

    public override int Area() {
        return this.Width * this.Height;
    }
}

class ShapeDisplay<T> where T : IShape {
    private T shape;

    public ShapeDisplay(T shape) {
        this.shape = shape;
    }

    public int Area() {
        return this.shape.ScaledArea();
    }
}

int main() {
    IShape shape = new Rectangle(4, 5);
    ShapeDisplay<IShape> display = new ShapeDisplay<IShape>(shape);
    print("Scaled rectangle area:");
    print_int(display.Area());
    print("Rectangles created:");
    print_int(Rectangle.Created);
    return 0;
}
