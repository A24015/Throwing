#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Logging/LogMacros.h"
#include "Engine/HitResult.h"
#include "ThrowWeponCharacter.generated.h"
#include "Blueprint/UserWidget.h"

// 前方宣言
class USpringArmComponent;
class UCameraComponent;
class UInputAction;
struct FInputActionValue;
class UNiagaraSystem;
class USoundBase;

DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

/**
 * A simple player-controllable third person character
 * Implements a controllable orbiting camera
 */
UCLASS(abstract)
class AThrowWeponCharacter : public ACharacter
{
	GENERATED_BODY()

	/** Camera boom positioning the camera behind the character */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> CameraBoom;

	/** Follow camera */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FollowCamera;

	// 被ダメージエフェクト
	UPROPERTY(EditDefaultsOnly, Category = "Effects")
	UNiagaraSystem* DamageEffect;

	// 死亡エフェクト
	UPROPERTY(EditDefaultsOnly, Category = "Effects")
	UNiagaraSystem* DeathEffect;

	// 被ダメージ音
	UPROPERTY(EditDefaultsOnly, Category = "Effects")
	USoundBase* DamageSound;

	// 死亡音
	UPROPERTY(EditDefaultsOnly, Category = "Effects")
	USoundBase* DeathSound;

	// 被ダメージ演出を全員に再生
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlayDamageEffect();

protected:

	/** Jump Input Action */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> JumpAction;

	/** Move Input Action */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> MoveAction;

	/** Look Input Action */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> LookAction;

	/** Mouse Look Input Action */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Input", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInputAction> MouseLookAction;

	// 自分を死亡させる入力アクション
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	UInputAction* DeathAction;

public:

	/** Constructor */
	AThrowWeponCharacter();

	// ダメージエフェクト用ウィジェット
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UUserWidget> DamageEffectWidgetClass;

	// 自分の画面にダメージエフェクトを表示する
	UFUNCTION(Client, Reliable)
	void ClientShowDamageEffect();

	UPROPERTY()
	TObjectPtr<UUserWidget> DamageEffectWidget;

	FTimerHandle DamageEffectTimerHandle;

	virtual void Tick(float DeltaTime) override;
protected:

	/** Initialize input action bindings */
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	/** Called for movement input */
	void Move(const FInputActionValue& Value);

	/** Called for looking input */
	void Look(const FInputActionValue& Value);

public:

	/** Handles move inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoMove(float Right, float Forward);

	/** Handles look inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoLook(float Yaw, float Pitch);

	/** Handles jump pressed inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoJumpStart();

	/** Handles jump pressed inputs from either controls or UI interfaces */
	UFUNCTION(BlueprintCallable, Category = "Input")
	virtual void DoJumpEnd();

	void Multicast_PlayDamageEffect_Implementation();

	// --- HPステータス ---
	//UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health")
	//float Health = 100.0f;

	//UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health")
	//float MaxHealth = 100.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Health")
	float Health = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Health")
	float MaxHealth = 100.0f;

	// Replicationに必要な宣言
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void Multicast_OnDeath_Implementation();
	// --- ダメージ処理 ---
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;


	UFUNCTION(NetMulticast, Reliable)
	void Multicast_OnDeath();
	// --- コンバット機能 ---
	/**
	 * カメラ正面に向かってライン判定を行います。
	 * @param OutHitResult ヒット結果が入る変数
	 * @param TraceDistance 判定を飛ばす距離（デフォルト1000cm）
	 * @return 有効なActorに当たった場合のみ true を返す
	 */
	UFUNCTION(BlueprintCallable, Category = "Combat")
	bool PerformLineTrace(FHitResult& OutHitResult, float TraceDistance = 1000.0f);

	void ServerSetPlayerName_Implementation(const FString& NewName);

	// 投げた武器との物理衝突を一時的に無効化する（BPから呼び出し可能）
	UFUNCTION(BlueprintCallable, Category = "Combat")
	void IgnoreThrownItemCollision(AActor* ThrownItem);
	void ClientShowDamageEffect_Implementation();
public:

	// プレイヤー名をサーバーに送る処理
	UFUNCTION(Server, Reliable)
	void ServerSetPlayerName(const FString& NewName);

	// 名前を送信済みかどうかを確認する変数
	bool bHasSentPlayerName = false;

	/** Returns CameraBoom subobject **/
	FORCEINLINE USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	/** Returns FollowCamera subobject **/
	FORCEINLINE UCameraComponent* GetFollowCamera() const { return FollowCamera; }

	// このキャラクターがすでに死亡処理をしたか保存する変数
	UPROPERTY()
	bool bIsDead;

	// --- 追記：最後に攻撃してきたコントローラーを記憶する変数 ---
	UPROPERTY()
	TObjectPtr<AController> LastInstigator;

	// --- 追記：場外（KillZ）に落ちた時の処理 ---
	virtual void FellOutOfWorld(const class UDamageType& dmgType) override;
	void DieByButton();

	
};