using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Numerics;

namespace FroSE.ScriptCore;

public static class NativeExports
{
    private static int _updateCount;
    private static float _lastDeltaTime;

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int GetPositionCallback(
        IntPtr scene,
        ulong entityID,
        out float x,
        out float y,
        out float z
    );

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int SetPositionCallback(
        IntPtr scene,
        ulong entityID,
        float x,
        float y,
        float z
    );

    private static GetPositionCallback? _getPosition;
    private static SetPositionCallback? _setPosition;

    private sealed class RunningScript
    {
        public string ClassName { get; }
        public ScriptBehaviour Behaviour { get; }

        public RunningScript(string className, ScriptBehaviour behaviour)
        {
            ClassName = className;
            Behaviour = behaviour;
        }
    }

    private static readonly Dictionary<ulong, RunningScript> _scripts = new();

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int Initialize()
    {
        _updateCount = 0;
        _lastDeltaTime = 0.0f;
        _scripts.Clear();

        return 1;
    }

    // Получаем функции доступа к ECS от C++
    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int ConfigureNativeApi(
        IntPtr getPosition,
        IntPtr setPosition)
    {
        if (getPosition == IntPtr.Zero || setPosition == IntPtr.Zero)
            return 0;

        _getPosition =
            Marshal.GetDelegateForFunctionPointer<GetPositionCallback>(getPosition);

        _setPosition =
            Marshal.GetDelegateForFunctionPointer<SetPositionCallback>(setPosition);

        return 1;
    }

    internal static Vector3 GetPosition(IntPtr scene, ulong entityID)
    {
        if (_getPosition == null)
            throw new InvalidOperationException("Native API is not initialized.");

        int result = _getPosition(
            scene, entityID,
            out float x, out float y, out float z
        );

        if (result == 0)
            throw new InvalidOperationException("Entity Transform not found.");

        return new Vector3(x, y, z);
    }

    internal static void SetPosition(
        IntPtr scene,
        ulong entityID,
        Vector3 position)
    {
        if (_setPosition == null)
            throw new InvalidOperationException("Native API is not initialized.");

        int result = _setPosition(
            scene, entityID,
            position.X, position.Y, position.Z
        );

        if (result == 0)
            throw new InvalidOperationException("Cannot update Entity Transform.");
    }

    private static void DestroyScriptInternal(ulong entityID)
    {
        if (!_scripts.TryGetValue(entityID, out var script))
            return;

        try
        {
            script.Behaviour.OnDestroy();
        }
        catch
        {
            // Исключения не должны выходить через native boundary.
        }

        _scripts.Remove(entityID);
    }

    // Создание и обновление скрипта сущности
    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int UpdateEntity(
        ulong entityID,
        IntPtr classNameUtf8,
        IntPtr sceneHandle,
        float deltaTime)
    {
        if (classNameUtf8 == IntPtr.Zero ||
            sceneHandle == IntPtr.Zero ||
            !float.IsFinite(deltaTime) ||
            deltaTime < 0.0f)
            return -1;

        try
        {
            string? className = Marshal.PtrToStringUTF8(classNameUtf8);

            if (string.IsNullOrWhiteSpace(className))
                return -2;

            if (!_scripts.TryGetValue(entityID, out var running) ||
                running.ClassName != className)
            {
                DestroyScriptInternal(entityID);

                Type? type = typeof(NativeExports).Assembly.GetType(className);

                if (type == null ||
                    type.IsAbstract ||
                    !typeof(ScriptBehaviour).IsAssignableFrom(type))
                    return -3;

                if (Activator.CreateInstance(type) is not ScriptBehaviour behaviour)
                    return -4;

                behaviour.Initialize(new ScriptContext(sceneHandle, entityID));

                running = new RunningScript(className, behaviour);
                _scripts[entityID] = running;
            }

            running.Behaviour.OnUpdate(deltaTime);

            return 0;
        }
        catch
        {
            return -5;
        }
    }

    // Удаление скрипта
    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static void DestroyScript(ulong entityID)
    {
        DestroyScriptInternal(entityID);
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static void Update(float deltaTime)
    {
        if (!float.IsFinite(deltaTime) || deltaTime < 0.0f)
            return;

        _lastDeltaTime = deltaTime;
        _updateCount++;
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int GetUpdateCount()
    {
        return _updateCount;
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static float GetLastDeltaTime()
    {
        return _lastDeltaTime;
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    public static void Shutdown()
    {
        var ids = new List<ulong>(_scripts.Keys);

        foreach (ulong id in ids)
            DestroyScriptInternal(id);

        _getPosition = null;
        _setPosition = null;

        _updateCount = 0;
        _lastDeltaTime = 0.0f;
    }
}