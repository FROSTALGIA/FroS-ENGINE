using System;
using System.Numerics;

namespace FroSE.ScriptCore;

public sealed class ScriptContext
{
    private readonly IntPtr _sceneHandle;

    public ulong EntityID { get; }

    internal ScriptContext(IntPtr sceneHandle, ulong entityID)
    {
        _sceneHandle = sceneHandle;
        EntityID = entityID;
    }

    public Vector3 Position
    {
        get => NativeExports.GetPosition(_sceneHandle, EntityID);
        set => NativeExports.SetPosition(_sceneHandle, EntityID, value);
    }
}