using UnityEngine;

namespace Tessera
{
    [DisallowMultipleComponent]
    public sealed class TesseraWorld : MonoBehaviour
    {
        [SerializeField] string engineId = "world";
        [SerializeField] string optionsJson = "{\"size\":193,\"device\":\"cpu\"}";
        [SerializeField] bool automaticStep = true;

        public Host Session { get; private set; }

        void OnEnable()
        {
            Session = new Host(engineId, optionsJson);
        }

        void FixedUpdate()
        {
            if (automaticStep) Session?.Tick(Time.fixedDeltaTime);
        }

        void OnDisable()
        {
            Session?.Dispose();
            Session = null;
        }
    }
}
