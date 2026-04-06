using UnityEngine;
using System;

// 定义用于反序列化 JSON 的数据结构 
[Serializable]
public class PostureData
{
    public long t; // 时间戳 

    // ⚠️ 注意：Unity JsonUtility 不支持多维数组 float[][]，必须拍平为一维数组 float[]
    // 数据按骨骼顺序依次排列：[px, py, pz, qx, qy, qz, qw, conf, px, py, pz...]
    public float[] j;
}

public class SkeletonController : MonoBehaviour
{
    private Animator animator;

    // 缓存所有骨骼 Transform 的数组，避免每帧查找 
    private Transform[] boneTransforms;

    // 假设我们按照特定的索引顺序映射到 Unity 的 HumanBodyBones 枚举 
    private readonly HumanBodyBones[] boneMapping = new HumanBodyBones[]
    {
        HumanBodyBones.Hips,           // Index 0 
        HumanBodyBones.Spine,          // Index 1 
        HumanBodyBones.RightUpperArm,  // Index 2 
        HumanBodyBones.RightLowerArm,  // Index 3 
        HumanBodyBones.LeftUpperArm,   // Index 4 
        HumanBodyBones.LeftLowerArm,   // Index 5 
        HumanBodyBones.RightUpperLeg,  // Index 6 
        HumanBodyBones.RightLowerLeg,  // Index 7 
        HumanBodyBones.LeftUpperLeg,   // Index 8 
        HumanBodyBones.LeftLowerLeg    // Index 9 
    };

    void Start()
    {
        // 获取模型上的 Animator 组件
        animator = GetComponent<Animator>();

        if (animator == null)
        {
            Debug.LogError("未找到 Animator 组件！请确保模型已设置为 Humanoid。");
            return;
        }

        // 初始化并缓存骨骼引用 
        boneTransforms = new Transform[boneMapping.Length];
        for (int i = 0; i < boneMapping.Length; i++)
        {
            boneTransforms[i] = animator.GetBoneTransform(boneMapping[i]);
            if (boneTransforms[i] == null)
            {
                Debug.LogWarning($"骨骼 {boneMapping[i]} 未找到映射！");
            }
        }
    }

    /// <summary> 
    /// 接收 Flutter 发送的 JSON 姿态数据 
    /// </summary> 
    public void UpdatePosture(string jsonString)
    {
        try
        {
            // 解析极简 JSON 
            PostureData data = JsonUtility.FromJson<PostureData>(jsonString);

            if (data == null || data.j == null) return;

            // 每个骨骼由 8 个 float 组成: [px, py, pz, qx, qy, qz, qw, conf]
            int elementsPerBone = 8;
            int boneCountInJson = data.j.Length / elementsPerBone;

            // 取 JSON 包含的骨骼数与定义骨骼数的最小值
            int count = Mathf.Min(boneCountInJson, boneTransforms.Length);

            for (int i = 0; i < count; i++)
            {
                if (boneTransforms[i] != null)
                {
                    int startIndex = i * elementsPerBone;

                    // 确保数组不越界且数据长度足够包含四元数
                    if (startIndex + 6 < data.j.Length)
                    {
                        // 提取四元数 (注意：Unity 是左手坐标系，可能需要根据传感器坐标系进行轴转换)
                        float qx = data.j[startIndex + 3];
                        float qy = data.j[startIndex + 4];
                        float qz = data.j[startIndex + 5];
                        float qw = data.j[startIndex + 6];

                        // 应用旋转 (通常使用 LocalRotation) 
                        boneTransforms[i].localRotation = new Quaternion(qx, qy, qz, qw);
                    }
                }
            }
        }
        catch (Exception e)
        {
            Debug.LogError("解析姿态数据失败: " + e.Message);
        }
    }
}