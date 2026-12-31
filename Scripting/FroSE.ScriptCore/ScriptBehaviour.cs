namespace FroSE.ScriptCore;

public abstract class ScriptBehaviour
{
    public ScriptContext Context { get; private set; } = null!;

    internal void Initialize(ScriptContext context)
    {
        Context = context;
        OnCreate();
    }

    public virtual void OnCreate() { }

    public virtual void OnUpdate(float deltaTime) { }

    public virtual void OnDestroy() { }
}