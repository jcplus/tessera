using System;
using Tessera;

class UnitySession
{
    static int Main()
    {
        using (var world = new Host("world", "{\"size\":33}"))
        {
            world.Call("terrain.brush", "{\"x\":16,\"z\":16,\"radius\":4,\"amount\":2}");
            var grid = world.Channel("terrain.height", out int size, out int comps);
            if (size != 33 || comps != 1 || grid[16 * size + 16] <= 0) return 1;
            world.Call("physics.add", "{\"position\":[8,5,8]}");
            if (!world.Tick(0.1)) return 2;
            Console.WriteLine(world.Call("physics.stats"));
        }
        return 0;
    }
}
