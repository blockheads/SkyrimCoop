#pragma once

// An actor's character controller (CommonLibSSE-NG bhkCharacterController), as far as the party's
// pass-through and the test harness's frozen actors use it.
struct bhkCharacterController
{
    // flags (CommonLibSSE-NG CHARACTER_FLAGS).
    static constexpr uint32_t kHitDamage = 1u << 7;
    static constexpr uint32_t kSupport = 1u << 8;
    // Player death sets this at 0x1406AB0B7. CharacterStep (78275) then keeps the Z input on land.
    static constexpr uint32_t kKeepVerticalInput = 1u << 11;
    static constexpr uint32_t kFarAway = 1u << 18;
    static constexpr uint32_t kNotPushable = 1u << 14;
    static constexpr uint32_t kRecordHits = 1u << 21;
    static constexpr uint32_t kNoCharacterCollisions = 1u << 27;
    // Filter info: the capsule's layer (low 7 bits) and its no-collision bit (AIProcess::EnterFurnitureCollision 40063).
    static constexpr uint32_t kCapsuleLayer = 30;
    static constexpr uint32_t kFilterNoCollision = 1u << 15;
    // state (hkpCharacterStateType): 1 jumping, 2 in the air, 3 climbing, 4 flying, 5 swimming.
    static constexpr int32_t kOnGround = 0;

    // 00 and 01 are NiRefObject's (its base); the controller's own start at 02.
    virtual ~bhkCharacterController() = 0;                                         // 00
    virtual void DeleteThis() = 0;                                                 // 01
    virtual void GetPositionImpl(void* apPosition, bool aCenterOffset) const = 0;  // 02
    virtual void SetPositionImpl(const void* apPosition, bool, bool) = 0;          // 03
    virtual void GetTransformImpl(void* apTransform) const = 0;                    // 04
    virtual void SetTransformImpl(const void* apTransform) = 0;                    // 05
    virtual void GetLinearVelocityImpl(void* apVelocity) const = 0;                // 06
    virtual void SetLinearVelocityImpl(const void* apVelocity) = 0;                // 07
    // Its bodies' filter info (CFilter): layer in the low 7 bits, the actor's system group in the high 16.
    virtual void GetCollisionFilterInfo(uint32_t& aFilterInfo) const = 0;          // 08
    virtual void Unk09() = 0;                                                      // 09
    virtual void Unk0A() = 0;                                                      // 0A
    virtual void Unk0B() = 0;                                                      // 0B
    virtual void Unk0C() = 0;                                                      // 0C
    virtual void CheckSupportImpl() = 0;                                           // 0D
    virtual void Unk0E() = 0;                                                      // 0E
    [[nodiscard]] virtual void* GetHavokWorld() const = 0;                                       // 0F
    [[nodiscard]] virtual struct hkpRigidBody* GetRigidBody() const = 0;                         // 10: its capsule


    uint8_t pad08[0x90 - 0x8]{};
    float outVelocity[4]{}; // 090, the last step's velocity
    uint8_t pad0A0[0x200 - 0xA0]{};
    int32_t state{}; // 200, context (1E0) currentState: hkpCharacterStateType, 0 on the ground, 2 in the air
    uint8_t pad204[0x218 - 0x204]{};
    uint32_t flags{}; // 218
    uint8_t pad21C[0x24C - 0x21C]{};
    float pitchAngle{};  // 24C: how a quadruped leans, set by its step (80138) and its feet on the ground (43690)
    float rollAngle{};   // 250
    uint8_t pad254[0x258 - 0x254]{};
    float scale{};       // 258
    uint8_t pad25C[0x260 - 0x25C]{};
    float actorHeight{}; // 260
    uint8_t pad264[0x290 - 0x264]{};
    float radius{};      // 290: the capsule's, Havok units
    float height{};      // 294
    uint8_t pad298[0x29C - 0x298]{};
    float lodDistance{}; // 29C (CommonLibSSE-NG): Actor::UpdateAnimation 37361 tracks heads only within range
    uint32_t size{};     // 2A0 (CommonLibSSE-NG): which shape it uses (CrosshairPickData::Pick skips a seated actor's at 1)
    uint8_t pad2A4[0x2A8 - 0x2A4]{};
    uint32_t supports{};                // 2A8: supporting constraints; UpdateGrab 40556 lets go at one on the held body
    uint8_t pad2AC[0x2B0 - 0x2AC]{};
    struct hkpRigidBody* supportBody{}; // 2B0 (CommonLibSSE-NG), set by the proxy's processConstraintsCallback 79130
    uint8_t pad2B8[0x340 - 0x2B8]{};
    // A bhkCharProxyController's (this part at its +0x10; vtable ID 240560): its hkpCharacterProxy
    // (bhkCharProxyController::GetLinearVelocityImpl 79145 reads it).
    void* proxy{};       // 340
};
static_assert(offsetof(bhkCharacterController, outVelocity) == 0x90);
static_assert(offsetof(bhkCharacterController, state) == 0x200);
static_assert(offsetof(bhkCharacterController, flags) == 0x218);
static_assert(offsetof(bhkCharacterController, pitchAngle) == 0x24C);
static_assert(offsetof(bhkCharacterController, rollAngle) == 0x250);
static_assert(offsetof(bhkCharacterController, lodDistance) == 0x29C);
static_assert(offsetof(bhkCharacterController, actorHeight) == 0x260);
static_assert(offsetof(bhkCharacterController, radius) == 0x290);
static_assert(offsetof(bhkCharacterController, size) == 0x2A0);
static_assert(offsetof(bhkCharacterController, supports) == 0x2A8);
static_assert(offsetof(bhkCharacterController, supportBody) == 0x2B0);
static_assert(offsetof(bhkCharacterController, proxy) == 0x340);

// The Havok proxy that walks the capsule: the steepest ground it climbs (no step height: the capsule rides edges).
struct hkpCharacterProxy
{
    uint8_t pad00[0xD8];
    float maxSlopeCosine; // D8
};
static_assert(offsetof(hkpCharacterProxy, maxSlopeCosine) == 0xD8);
