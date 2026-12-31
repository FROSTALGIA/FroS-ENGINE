using System.Numerics;

namespace FroSE.ScriptCore;

public sealed class MoveScript : ScriptBehaviour
{
    public float Speed { get; set; } = 2.0f;

    public override void OnCreate()
    {
        // Скрипт запущен
    }

    public override void OnUpdate(float deltaTime)
    {
        Vector3 position = Context.Position;

        position.X += Speed * deltaTime;

        Context.Position = position;
    }

    public override void OnDestroy()
    {
        // Скрипт остановлен
    }
}