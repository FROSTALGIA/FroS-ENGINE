using System.Numerics;

namespace FroSE.ScriptCore;

public sealed class TestScript : ScriptBehaviour
{
    public float Speed { get; set; } = 2.0f;

    public override void OnCreate()
    {
    }

    public override void OnUpdate(float deltaTime)
    {
        Vector3 position = Context.Position;
        position.X += Speed * deltaTime;
        Context.Position = position;
    }

    public override void OnDestroy()
    {
    }
}
